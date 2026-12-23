#include "webdavfs.h"

#include <tinyxml2.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <sys/socket.h>
#include <thread>

#ifdef __SWITCH__
extern bool g_application_mode;
#endif

namespace {

static std::atomic<uint64_t> g_webdav_abort_gen{0};

static std::string toLowerStr(const std::string &s) {
	std::string out = s;
	std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
	return out;
}

static std::string trimStr(const std::string &s) {
	size_t start = 0;
	while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
		++start;
	}
	size_t end = s.size();
	while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
		--end;
	}
	return s.substr(start, end - start);
}

static std::string xmlLocalName(const char *name) {
	if (!name) return "";
	const char *colon = std::strchr(name, ':');
	return toLowerStr(colon ? (colon + 1) : name);
}

static const tinyxml2::XMLElement *findFirstChildByLocalName(const tinyxml2::XMLElement *parent, const std::string &target_lower) {
	if (!parent) return nullptr;
	for (const tinyxml2::XMLElement *child = parent->FirstChildElement(); child != nullptr; child = child->NextSiblingElement()) {
		if (xmlLocalName(child->Name()) == target_lower) {
			return child;
		}
	}
	return nullptr;
}

static bool parseIso8601(const std::string &s, time_t &out_time) {
	int year = 0, mon = 0, day = 0, hour = 0, min = 0, sec = 0;
	if (std::sscanf(s.c_str(), "%d-%d-%dT%d:%d:%d", &year, &mon, &day, &hour, &min, &sec) >= 6) {
		struct tm t = {};
		t.tm_year = year - 1900;
		t.tm_mon = mon - 1;
		t.tm_mday = day;
		t.tm_hour = hour;
		t.tm_min = min;
		t.tm_sec = sec;
		time_t res = mktime(&t);
		if (res != static_cast<time_t>(-1)) {
			out_time = res;
			return true;
		}
	}
	return false;
}

static time_t parseWebDAVDate(const std::string &date_str) {
	std::string trimmed = trimStr(date_str);
	if (trimmed.empty()) return 0;
	time_t parsed = curl_getdate(trimmed.c_str(), nullptr);
	if (parsed != static_cast<time_t>(-1)) {
		return parsed;
	}
	time_t iso = 0;
	if (parseIso8601(trimmed, iso)) {
		return iso;
	}
	return 0;
}

static int hexVal(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

static size_t stringWriteCallback(void *contents, size_t size, size_t nmemb, void *userp) {
	size_t realsize = size * nmemb;
	auto *out = static_cast<std::string *>(userp);
	out->append(static_cast<const char *>(contents), realsize);
	return realsize;
}

static const char *PROPFIND_BODY =
	"<?xml version=\"1.0\" encoding=\"utf-8\"?>"
	"<D:propfind xmlns:D=\"DAV:\">"
	"<D:prop>"
	"<D:resourcetype/>"
	"<D:getcontentlength/>"
	"<D:getlastmodified/>"
	"<D:creationdate/>"
	"</D:prop>"
	"</D:propfind>";

static const char *PROPFIND_ALLPROP_BODY =
	"<?xml version=\"1.0\" encoding=\"utf-8\"?>"
	"<D:propfind xmlns:D=\"DAV:\">"
	"<D:allprop/>"
	"</D:propfind>";

static std::string extractPathFromUrlOrHref(const std::string &raw, bool *ends_with_slash_out = nullptr) {
	std::string href = trimStr(raw);
	size_t scheme_pos = href.find("://");
	if (scheme_pos != std::string::npos) {
		size_t path_start = href.find('/', scheme_pos + 3);
		href = (path_start != std::string::npos) ? href.substr(path_start) : "/";
	}
	size_t q_pos = href.find_first_of("?#");
	if (q_pos != std::string::npos) {
		href = href.substr(0, q_pos);
	}
	if (ends_with_slash_out) {
		*ends_with_slash_out = (!href.empty() && href.back() == '/');
	}
	return href;
}

static bool isHttp2xxStatus(const std::string &status_raw) {
	std::string s = trimStr(status_raw);
	if (s.empty()) return true;
	long code = 0;
	if (toLowerStr(s).rfind("http/", 0) == 0) {
		size_t sp = s.find(' ');
		if (sp != std::string::npos) {
			code = std::strtol(s.c_str() + sp + 1, nullptr, 10);
		}
	} else {
		code = std::strtol(s.c_str(), nullptr, 10);
	}
	return (code >= 200 && code < 300);
}

static constexpr size_t WEBDAV_MAX_SKIP_BYTES = 2 * 1024 * 1024;
static constexpr size_t WEBDAV_RING_LOW_WATER = 512 * 1024;
static constexpr long WEBDAV_CURL_BUFFER_SIZE = 524288L;

static size_t defaultRingCapacity() {
#ifdef __SWITCH__
	return g_application_mode ? (16 * 1024 * 1024) : (4 * 1024 * 1024);
#else
	return 4 * 1024 * 1024;
#endif
}

static int webdavSockoptCallback(void *, curl_socket_t curlfd, curlsocktype) {
	int rcvbuf = 1024 * 1024;
	setsockopt(curlfd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
	return CURL_SOCKOPT_OK;
}

struct WebDAVAuthSnapshot {
	long http_auth_mode = CURLAUTH_BASIC;
	std::string username;
	std::string password;
};

} // namespace

struct WebDAVDirHandle {
	std::vector<WebDAVDirEntry> entries;
	size_t diridx = 0;
};

struct WebDAVFileHandle {
	std::string url;
	struct stat st = {};
	off_t logical_offset = 0;
	off_t stream_read_offset = 0;

	CURLM *multi = nullptr;
	CURL *easy = nullptr;
	bool easy_in_multi = false;
	bool stream_active = false;
	long last_http_code = 0;

	// Ring buffer & background prefetch synchronization
	std::mutex ring_mutex;
	std::condition_variable ring_cv;
	std::vector<uint8_t> ring_buf;
	size_t ring_cap = 0;
	size_t ring_head = 0;
	size_t ring_tail = 0;
	size_t ring_count = 0;
	bool stream_eof = false;
	bool stream_error = false;
	int stream_errno = 0;
	off_t stream_produced_offset = 0;

	// Overflow staging buffer touched exclusively by prefetch_thread
	std::vector<uint8_t> overflow;
	size_t overflow_head = 0;
	size_t bytes_in_perform = 0;

	std::thread prefetch_thread;
	std::atomic<bool> stop_flag{false};

	std::mutex file_mutex;
	uint64_t open_gen = 0;

	WebDAVFileHandle() = default;

	~WebDAVFileHandle() {
		stop_flag.store(true, std::memory_order_release);
		ring_cv.notify_all();
		std::scoped_lock lk(file_mutex);
		stopStream();
		if (easy) {
			curl_easy_cleanup(easy);
			easy = nullptr;
		}
		if (multi) {
			curl_multi_cleanup(multi);
			multi = nullptr;
		}
	}

	bool isAborted() const {
		return stop_flag.load(std::memory_order_acquire) ||
			(g_webdav_abort_gen.load(std::memory_order_acquire) != open_gen);
	}

	void ensureRingAllocated() {
		if (ring_cap > 0) return;
		size_t cap = defaultRingCapacity();
		off_t fsize = st.st_size;
		if (fsize > 0) {
			size_t min_cap = 64 * 1024;
			if (static_cast<uint64_t>(fsize) < cap) {
				cap = std::max(min_cap, static_cast<size_t>(fsize));
			}
		}
		ring_buf.resize(cap);
		ring_cap = cap;
		ring_head = 0;
		ring_tail = 0;
		ring_count = 0;
	}

	// Must be called with ring_mutex held. Returns bytes actually written.
	size_t ringWriteLocked(const uint8_t *src, size_t n) {
		size_t space = ring_cap - ring_count;
		size_t w = std::min(n, space);
		if (w == 0) return 0;
		size_t first = std::min(w, ring_cap - ring_tail);
		std::memcpy(ring_buf.data() + ring_tail, src, first);
		if (w > first) {
			std::memcpy(ring_buf.data(), src + first, w - first);
		}
		ring_tail = (ring_tail + w) % ring_cap;
		ring_count += w;
		return w;
	}

	// Must be called with ring_mutex held. Returns bytes actually read.
	size_t ringReadLocked(uint8_t *dst, size_t n) {
		size_t r = std::min(n, ring_count);
		if (r == 0) return 0;
		size_t first = std::min(r, ring_cap - ring_head);
		std::memcpy(dst, ring_buf.data() + ring_head, first);
		if (r > first) {
			std::memcpy(dst + first, ring_buf.data(), r - first);
		}
		ring_head = (ring_head + r) % ring_cap;
		ring_count -= r;
		return r;
	}

	// Must be called with ring_mutex held. Returns bytes discarded.
	size_t ringDiscardLocked(size_t n) {
		size_t d = std::min(n, ring_count);
		if (d == 0) return 0;
		ring_head = (ring_head + d) % ring_cap;
		ring_count -= d;
		return d;
	}

	void detachEasyLocked() {
		if (multi && easy && easy_in_multi) {
			curl_multi_remove_handle(multi, easy);
			easy_in_multi = false;
		}
		last_http_code = 0;
	}

	// Must be called with file_mutex held (or from destructor under file_mutex).
	void stopStream() {
		stop_flag.store(true, std::memory_order_release);
		ring_cv.notify_all();
		if (prefetch_thread.joinable()) {
			prefetch_thread.join();
		}
		detachEasyLocked();
		{
			std::scoped_lock rlk(ring_mutex);
			ring_head = 0;
			ring_tail = 0;
			ring_count = 0;
			stream_eof = false;
			stream_error = false;
			stream_errno = 0;
		}
		overflow.clear();
		overflow_head = 0;
		stream_active = false;
		stop_flag.store(false, std::memory_order_release);
	}

	void startStream(off_t start_offset, const WebDAVAuthSnapshot &auth) {
		stopStream();
		ensureRingAllocated();
		{
			std::scoped_lock rlk(ring_mutex);
			ring_head = 0;
			ring_tail = 0;
			ring_count = 0;
			stream_eof = false;
			stream_error = false;
			stream_errno = 0;
			stream_produced_offset = start_offset;
		}
		stream_read_offset = start_offset;
		stop_flag.store(false, std::memory_order_release);
		stream_active = true;
		prefetch_thread = std::thread(&WebDAVFileHandle::prefetchLoop, this, start_offset, auth);
	}

	void prefetchLoop(off_t initial_offset, WebDAVAuthSnapshot auth) {
		off_t next_offset = initial_offset;
		bool need_notify = false;
		(void)need_notify;

		auto setup_curl = [&](off_t offset) -> bool {
			detachEasyLocked();
			curl_easy_reset(easy);
			curl_easy_setopt(easy, CURLOPT_SSL_VERIFYPEER, 0L);
			curl_easy_setopt(easy, CURLOPT_SSL_VERIFYHOST, 0L);
			curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 1L);
			curl_easy_setopt(easy, CURLOPT_POSTREDIR, CURL_REDIR_POST_ALL);
			curl_easy_setopt(easy, CURLOPT_MAXREDIRS, 10L);
			curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
			curl_easy_setopt(easy, CURLOPT_TCP_KEEPALIVE, 1L);
			curl_easy_setopt(easy, CURLOPT_TCP_NODELAY, 1L);
			curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 15L);
			curl_easy_setopt(easy, CURLOPT_USERAGENT, "NXMP/0.9.4");
			if (!auth.username.empty() || !auth.password.empty()) {
				curl_easy_setopt(easy, CURLOPT_HTTPAUTH, auth.http_auth_mode);
				curl_easy_setopt(easy, CURLOPT_USERNAME, auth.username.c_str());
				curl_easy_setopt(easy, CURLOPT_PASSWORD, auth.password.c_str());
			}

			curl_easy_setopt(easy, CURLOPT_URL, url.c_str());
			curl_easy_setopt(easy, CURLOPT_FAILONERROR, 1L);
			curl_easy_setopt(easy, CURLOPT_BUFFERSIZE, WEBDAV_CURL_BUFFER_SIZE);
			curl_easy_setopt(easy, CURLOPT_SOCKOPTFUNCTION, webdavSockoptCallback);
			curl_easy_setopt(easy, CURLOPT_LOW_SPEED_LIMIT, 1L);
			curl_easy_setopt(easy, CURLOPT_LOW_SPEED_TIME, 30L);
			curl_easy_setopt(easy, CURLOPT_HEADERFUNCTION, WebDAVFileHandle::headerCallback);
			curl_easy_setopt(easy, CURLOPT_HEADERDATA, this);
			curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, WebDAVFileHandle::writeCallback);
			curl_easy_setopt(easy, CURLOPT_WRITEDATA, this);
			if (offset > 0) {
				curl_easy_setopt(easy, CURLOPT_RESUME_FROM_LARGE, static_cast<curl_off_t>(offset));
			}

			overflow.clear();
			overflow_head = 0;
			last_http_code = 0;

			CURLMcode mc = curl_multi_add_handle(multi, easy);
			if (mc != CURLM_OK) {
				return false;
			}
			easy_in_multi = true;
			return true;
		};

		auto flush_overflow = [&]() -> bool {
			if (overflow_head >= overflow.size()) return true;
			size_t written = 0;
			size_t prev_count = 0;
			{
				std::scoped_lock rlk(ring_mutex);
				prev_count = ring_count;
				size_t rem = overflow.size() - overflow_head;
				written = ringWriteLocked(overflow.data() + overflow_head, rem);
				overflow_head += written;
				stream_produced_offset += static_cast<off_t>(written);
			}
			if (written > 0 && prev_count == 0) {
				ring_cv.notify_one();
			}
			if (overflow_head >= overflow.size()) {
				overflow.clear();
				overflow_head = 0;
				return true;
			}
			return false;
		};

		for (int attempt = 0; attempt < 2; ++attempt) {
			if (isAborted()) {
				detachEasyLocked();
				std::scoped_lock rlk(ring_mutex);
				stream_error = true;
				stream_errno = EINTR;
				stream_eof = true;
				ring_cv.notify_all();
				return;
			}

			if (!setup_curl(next_offset)) {
				std::scoped_lock rlk(ring_mutex);
				stream_error = true;
				stream_errno = EIO;
				stream_eof = true;
				ring_cv.notify_all();
				return;
			}

			bool done = false;
			CURLcode done_res = CURLE_OK;

			while (!isAborted() && !done) {
				// Backpressure: wait until overflow is flushed and ring has free space
				if (!flush_overflow()) {
					std::unique_lock<std::mutex> rlk(ring_mutex);
					ring_cv.wait_for(rlk, std::chrono::milliseconds(50), [&]() {
						return isAborted() || (ring_cap - ring_count) > 0;
					});
					continue;
				}
				{
					size_t low_water = std::min(WEBDAV_RING_LOW_WATER, ring_cap / 2);
					std::unique_lock<std::mutex> rlk(ring_mutex);
					if ((ring_cap - ring_count) < low_water) {
						ring_cv.wait_for(rlk, std::chrono::milliseconds(50), [&]() {
							return isAborted() || (ring_cap - ring_count) >= low_water;
						});
						continue;
					}
				}

				int still_running = 0;
				bytes_in_perform = 0;
				CURLMcode mc = curl_multi_perform(multi, &still_running);
				if (mc != CURLM_OK) {
					done = true;
					done_res = CURLE_RECV_ERROR;
					break;
				}

				int msgs_left = 0;
				while (CURLMsg *msg = curl_multi_info_read(multi, &msgs_left)) {
					if (msg->msg == CURLMSG_DONE && msg->easy_handle == easy) {
						done = true;
						done_res = msg->data.result;
					}
				}

				if (done || still_running == 0) {
					done = true;
					break;
				}

				// If callback spilled into overflow or delivered data, loop immediately without polling
				if (overflow_head < overflow.size() || bytes_in_perform > 0) {
					continue;
				}

				CURLMcode poll_rc = curl_multi_poll(multi, nullptr, 0, 50, nullptr);
				if (poll_rc != CURLM_OK) {
					done = true;
					done_res = CURLE_RECV_ERROR;
					break;
				}
			}

			// Flush any remaining staged bytes into the ring buffer before finishing/retrying
			while (!isAborted() && !flush_overflow()) {
				std::unique_lock<std::mutex> rlk(ring_mutex);
				ring_cv.wait_for(rlk, std::chrono::milliseconds(50), [&]() {
					return isAborted() || (ring_cap - ring_count) > 0;
				});
			}

			if (isAborted()) {
				detachEasyLocked();
				std::scoped_lock rlk(ring_mutex);
				stream_error = true;
				stream_errno = EINTR;
				stream_eof = true;
				ring_cv.notify_all();
				return;
			}

			off_t cur_produced = 0;
			off_t file_size = 0;
			{
				std::scoped_lock rlk(ring_mutex);
				cur_produced = stream_produced_offset;
				file_size = st.st_size;
			}

			long resp_code = 0;
			curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &resp_code);
			detachEasyLocked();

			if (done_res == CURLE_OK) {
				if (attempt == 0 && file_size > 0 && cur_produced < file_size) {
					// Premature clean EOF (e.g., idle server disconnect) -> retry once
					next_offset = cur_produced;
					continue;
				}
				std::scoped_lock rlk(ring_mutex);
				stream_eof = true;
				ring_cv.notify_all();
				return;
			}

			if (resp_code == 416) {
				std::scoped_lock rlk(ring_mutex);
				stream_eof = true;
				ring_cv.notify_all();
				return;
			}

			// Do not retry permanent 4xx errors (except 408/429)
			if (resp_code >= 400 && resp_code < 500 && resp_code != 408 && resp_code != 429) {
				std::scoped_lock rlk(ring_mutex);
				stream_error = true;
				stream_errno = (resp_code == 404) ? ENOENT : EACCES;
				stream_eof = true;
				ring_cv.notify_all();
				return;
			}

			if (attempt == 0) {
				next_offset = cur_produced;
				continue;
			}

			std::scoped_lock rlk(ring_mutex);
			stream_error = true;
			stream_errno = EIO;
			stream_eof = true;
			ring_cv.notify_all();
			return;
		}
	}

	static size_t headerCallback(char *buffer, size_t size, size_t nitems, void *userdata) {
		size_t realsize = size * nitems;
		auto *fh = static_cast<WebDAVFileHandle *>(userdata);
		std::string line(buffer, realsize);

		if (line.rfind("HTTP/", 0) == 0) {
			long code = 0;
			size_t sp = line.find(' ');
			if (sp != std::string::npos) {
				code = std::strtol(line.c_str() + sp + 1, nullptr, 10);
			}
			fh->last_http_code = code;
			return realsize;
		}

		// Only update file size from final 200/206 responses (ignore 3xx redirect headers!)
		std::string lower = toLowerStr(line);
		off_t detected_size = 0;
		if (fh->last_http_code == 206 && lower.rfind("content-range:", 0) == 0) {
			size_t slash = line.find('/');
			if (slash != std::string::npos) {
				std::string total_str = trimStr(line.substr(slash + 1));
				if (!total_str.empty() && total_str != "*") {
					unsigned long long total = std::strtoull(total_str.c_str(), nullptr, 10);
					if (total > 0) {
						detected_size = static_cast<off_t>(total);
					}
				}
			}
		} else if (fh->last_http_code == 200 && lower.rfind("content-length:", 0) == 0) {
			std::string len_str = trimStr(line.substr(15));
			unsigned long long clen = std::strtoull(len_str.c_str(), nullptr, 10);
			if (clen > 0) {
				detected_size = static_cast<off_t>(clen);
			}
		}

		if (detected_size > 0) {
			std::scoped_lock rlk(fh->ring_mutex);
			if (fh->st.st_size <= 0) {
				fh->st.st_size = detected_size;
			}
		}

		return realsize;
	}

	static size_t writeCallback(void *contents, size_t size, size_t nmemb, void *userdata) {
		size_t realsize = size * nmemb;
		auto *fh = static_cast<WebDAVFileHandle *>(userdata);

		// Discard body of HTTP 3xx/4xx/5xx responses
		if (fh->last_http_code >= 300) {
			return realsize;
		}

		if (realsize > 0) {
			fh->bytes_in_perform += realsize;
			const auto *bytes = static_cast<const uint8_t *>(contents);
			if (fh->overflow_head < fh->overflow.size()) {
				fh->overflow.insert(fh->overflow.end(), bytes, bytes + realsize);
				return realsize;
			}
			size_t written = 0;
			size_t prev_count = 0;
			{
				std::scoped_lock rlk(fh->ring_mutex);
				prev_count = fh->ring_count;
				written = fh->ringWriteLocked(bytes, realsize);
				fh->stream_produced_offset += static_cast<off_t>(written);
			}
			if (written > 0 && prev_count == 0) {
				fh->ring_cv.notify_one();
			}
			if (written < realsize) {
				fh->overflow.insert(fh->overflow.end(), bytes + written, bytes + realsize);
			}
		}
		return realsize;
	}
};

// ============================================================================
// Static URL / Path / XML Helpers
// ============================================================================

std::string CWEBDAVFS::percentDecode(const std::string &in) {
	std::string out;
	out.reserve(in.size());
	for (size_t i = 0; i < in.size(); ++i) {
		if (in[i] == '%' && i + 2 < in.size()) {
			int hi = hexVal(in[i + 1]);
			int lo = hexVal(in[i + 2]);
			if (hi >= 0 && lo >= 0) {
				out.push_back(static_cast<char>((hi << 4) | lo));
				i += 2;
				continue;
			}
		}
		out.push_back(in[i]);
	}
	return out;
}

std::string CWEBDAVFS::encodePath(const std::string &decoded_path) {
	static const char HEX[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(decoded_path.size() * 3 / 2 + 2);

	if (decoded_path.empty() || decoded_path[0] != '/') {
		out.push_back('/');
	}

	for (size_t i = 0; i < decoded_path.size(); ++i) {
		unsigned char c = static_cast<unsigned char>(decoded_path[i]);
		if (c == '/') {
			if (out.empty() || out.back() != '/') {
				out.push_back('/');
			}
		} else if ((c >= 'A' && c <= 'Z') ||
		           (c >= 'a' && c <= 'z') ||
		           (c >= '0' && c <= '9') ||
		           c == '-' || c == '.' || c == '_' || c == '~') {
			out.push_back(static_cast<char>(c));
		} else {
			out.push_back('%');
			out.push_back(HEX[(c >> 4) & 0x0F]);
			out.push_back(HEX[c & 0x0F]);
		}
	}

	if (out.empty()) {
		out = "/";
	}
	return out;
}

std::string CWEBDAVFS::normalizePath(const std::string &p) {
	std::string out;
	out.reserve(p.size() + 1);
	out.push_back('/');
	for (size_t i = 0; i < p.size(); ++i) {
		char c = (p[i] == '\\') ? '/' : p[i];
		if (c == '/') {
			if (out.back() != '/') {
				out.push_back('/');
			}
		} else {
			out.push_back(c);
		}
	}
	while (out.size() > 1 && out.back() == '/') {
		out.pop_back();
	}
	return out;
}

bool CWEBDAVFS::parseWebDAVUrl(const std::string &url, WebDAVUrlInfo &out) {
	out = WebDAVUrlInfo{};
	std::string s = trimStr(url);
	if (s.empty()) return false;

	size_t scheme_pos = s.find("://");
	if (scheme_pos == std::string::npos) return false;

	out.scheme = toLowerStr(s.substr(0, scheme_pos));
	if (out.scheme == "webdavs" || out.scheme == "davs" || out.scheme == "https") {
		out.use_ssl = true;
	} else if (out.scheme == "webdav" || out.scheme == "dav" || out.scheme == "http") {
		out.use_ssl = false;
	} else {
		return false;
	}

	size_t rest_start = scheme_pos + 3;
	size_t path_pos = s.find_first_of("/?#", rest_start);
	std::string authority;
	std::string raw_path;

	if (path_pos == std::string::npos) {
		authority = s.substr(rest_start);
		raw_path = "/";
	} else {
		authority = s.substr(rest_start, path_pos - rest_start);
		if (s[path_pos] == '/') {
			size_t q_pos = s.find_first_of("?#", path_pos);
			raw_path = (q_pos == std::string::npos) ? s.substr(path_pos) : s.substr(path_pos, q_pos - path_pos);
		} else {
			raw_path = "/";
		}
	}

	if (authority.empty()) return false;

	// Use rfind('@') so passwords containing '@' work in URL form
	std::string hostport = authority;
	size_t at_pos = authority.rfind('@');
	if (at_pos != std::string::npos) {
		std::string userinfo = authority.substr(0, at_pos);
		hostport = authority.substr(at_pos + 1);
		size_t colon_pos = userinfo.find(':');
		if (colon_pos != std::string::npos) {
			out.username = percentDecode(userinfo.substr(0, colon_pos));
			out.password = percentDecode(userinfo.substr(colon_pos + 1));
		} else {
			out.username = percentDecode(userinfo);
		}
	}

	if (hostport.empty()) return false;

	// Parse host and optional port (supporting IPv6 [::1]:port)
	if (hostport.front() == '[') {
		size_t close_br = hostport.find(']');
		if (close_br == std::string::npos) return false;
		out.host = hostport.substr(0, close_br + 1);
		if (close_br + 1 < hostport.size() && hostport[close_br + 1] == ':') {
			std::string port_str = hostport.substr(close_br + 2);
			if (!port_str.empty()) {
				out.port = std::atoi(port_str.c_str());
			}
		}
	} else {
		size_t colon_pos = hostport.rfind(':');
		if (colon_pos != std::string::npos) {
			out.host = hostport.substr(0, colon_pos);
			std::string port_str = hostport.substr(colon_pos + 1);
			if (!port_str.empty()) {
				out.port = std::atoi(port_str.c_str());
			}
		} else {
			out.host = hostport;
		}
	}

	if (out.host.empty()) return false;

	std::string decoded_path = normalizePath(percentDecode(raw_path));
	out.path = (decoded_path == "/") ? "" : decoded_path;
	out.valid = true;
	return true;
}

bool CWEBDAVFS::parsePropfindXml(const std::string &xml, const std::string &requested_remote_path, const std::string &internal_dir_path, std::vector<WebDAVDirEntry> &out_entries, WebDAVDirEntry *self_entry, const std::string &effective_remote_path) {
	out_entries.clear();

	tinyxml2::XMLDocument doc;
	if (doc.Parse(xml.c_str(), xml.size()) != tinyxml2::XML_SUCCESS) {
		return false;
	}

	const tinyxml2::XMLElement *root = doc.RootElement();
	if (!root) return false;

	std::string req_norm = normalizePath(requested_remote_path);
	std::string eff_norm = effective_remote_path.empty() ? "" : normalizePath(effective_remote_path);
	std::string int_dir_norm = normalizePath(internal_dir_path);

	for (const tinyxml2::XMLElement *resp = root->FirstChildElement(); resp != nullptr; resp = resp->NextSiblingElement()) {
		if (xmlLocalName(resp->Name()) != "response") {
			continue;
		}

		const tinyxml2::XMLElement *href_el = findFirstChildByLocalName(resp, "href");
		if (!href_el || !href_el->GetText()) {
			continue;
		}

		std::string raw_href = trimStr(href_el->GetText());
		if (raw_href.empty()) continue;

		bool href_ends_with_slash = false;
		std::string href = extractPathFromUrlOrHref(raw_href, &href_ends_with_slash);
		std::string decoded_raw_href = percentDecode(href);
		bool is_relative_self = (decoded_raw_href.empty() || decoded_raw_href == "." || decoded_raw_href == "./");
		std::string decoded_href = normalizePath(decoded_raw_href);

		// Parse properties from 2xx propstat blocks (or direct <prop> fallback)
		bool is_dir = false;
		bool has_resourcetype = false;
		std::string content_type;
		uint64_t content_length = 0;
		time_t mtime = 0;
		time_t ctime_val = 0;

		auto parse_prop = [&](const tinyxml2::XMLElement *prop) {
			if (!prop) return;

			const tinyxml2::XMLElement *rt = findFirstChildByLocalName(prop, "resourcetype");
			if (rt) {
				has_resourcetype = true;
				if (findFirstChildByLocalName(rt, "collection") != nullptr) {
					is_dir = true;
				}
			}

			const tinyxml2::XMLElement *ct = findFirstChildByLocalName(prop, "getcontenttype");
			if (ct && ct->GetText()) {
				content_type = toLowerStr(trimStr(ct->GetText()));
			}

			const tinyxml2::XMLElement *cl = findFirstChildByLocalName(prop, "getcontentlength");
			if (cl && cl->GetText()) {
				content_length = std::strtoull(trimStr(cl->GetText()).c_str(), nullptr, 10);
			}

			const tinyxml2::XMLElement *lm = findFirstChildByLocalName(prop, "getlastmodified");
			if (lm && lm->GetText()) {
				time_t t = parseWebDAVDate(lm->GetText());
				if (t > 0) mtime = t;
			}

			const tinyxml2::XMLElement *cd = findFirstChildByLocalName(prop, "creationdate");
			if (cd && cd->GetText()) {
				time_t t = parseWebDAVDate(cd->GetText());
				if (t > 0) ctime_val = t;
			}
		};

		bool saw_propstat = false;
		for (const tinyxml2::XMLElement *propstat = resp->FirstChildElement(); propstat != nullptr; propstat = propstat->NextSiblingElement()) {
			if (xmlLocalName(propstat->Name()) != "propstat") {
				continue;
			}
			saw_propstat = true;

			const tinyxml2::XMLElement *status_el = findFirstChildByLocalName(propstat, "status");
			if (status_el && status_el->GetText()) {
				if (!isHttp2xxStatus(status_el->GetText())) {
					continue;
				}
			}

			parse_prop(findFirstChildByLocalName(propstat, "prop"));
		}

		if (!saw_propstat) {
			parse_prop(findFirstChildByLocalName(resp, "prop"));
		}

		if (!has_resourcetype && (href_ends_with_slash || content_type == "httpd/unix-directory")) {
			is_dir = true;
		}
		if (mtime == 0 && ctime_val > 0) {
			mtime = ctime_val;
		}

		struct stat st = {};
		st.st_mode = is_dir ? (S_IFDIR | 0755) : (S_IFREG | 0644);
		st.st_nlink = 1;
		st.st_uid = 1;
		st.st_gid = 2;
		st.st_size = is_dir ? 0 : static_cast<off_t>(content_length);
		st.st_atime = mtime;
		st.st_mtime = mtime;
		st.st_ctime = (ctime_val > 0) ? ctime_val : mtime;

		// Check if this entry is the requested resource itself
		if (is_relative_self || decoded_href == req_norm || (!eff_norm.empty() && decoded_href == eff_norm)) {
			if (self_entry) {
				self_entry->fullpathname = int_dir_norm;
				self_entry->st = st;
				size_t last_sl = decoded_href.rfind('/');
				self_entry->name = (last_sl != std::string::npos) ? decoded_href.substr(last_sl + 1) : decoded_href;
			}
			continue;
		}

		// Extract entry basename from decoded_href
		size_t last_slash = decoded_href.rfind('/');
		std::string entry_name = (last_slash != std::string::npos) ? decoded_href.substr(last_slash + 1) : decoded_href;
		if (entry_name.empty() || entry_name == "." || entry_name == "..") {
			continue;
		}

		WebDAVDirEntry entry;
		entry.name = entry_name;
		if (int_dir_norm == "/") {
			entry.fullpathname = "/" + entry_name;
		} else {
			entry.fullpathname = int_dir_norm + "/" + entry_name;
		}
		entry.st = st;
		out_entries.push_back(std::move(entry));
	}

	return true;
}

// ============================================================================
// Constructors / Destructor
// ============================================================================

void CWEBDAVFS::initDevoptab() {
#ifdef __SWITCH__
	devoptab = {
		.name         = this->name.data(),
		.structSize   = sizeof(CWEBDAVFSFile),
		.open_r       = CWEBDAVFS::webdavfs_open,
		.close_r      = CWEBDAVFS::webdavfs_close,
		.read_r       = CWEBDAVFS::webdavfs_read,
		.seek_r       = CWEBDAVFS::webdavfs_seek,
		.fstat_r      = CWEBDAVFS::webdavfs_fstat,
		.stat_r       = CWEBDAVFS::webdavfs_stat,
		.chdir_r      = CWEBDAVFS::webdavfs_chdir,
		.dirStateSize = sizeof(CWEBDAVFSDir),
		.diropen_r    = CWEBDAVFS::webdavfs_diropen,
		.dirreset_r   = CWEBDAVFS::webdavfs_dirreset,
		.dirnext_r    = CWEBDAVFS::webdavfs_dirnext,
		.dirclose_r   = CWEBDAVFS::webdavfs_dirclose,
		.statvfs_r    = CWEBDAVFS::webdavfs_statvfs,
		.deviceData   = this,
		.lstat_r      = CWEBDAVFS::webdavfs_lstat,
	};
#endif
}

CWEBDAVFS::CWEBDAVFS(std::string _url, std::string _name, std::string _mount_name)
	: name(std::move(_name)), mount_name(std::move(_mount_name)) {
	WebDAVUrlInfo info;
	if (parseWebDAVUrl(_url, info)) {
		use_ssl = info.use_ssl;
		host = info.host;
		port = info.port;
		username = info.username;
		password = info.password;
		base_remote_path = info.path;
		config_valid = true;
	} else {
		errormsg = "Invalid WebDAV URL";
		config_valid = false;
	}
	initDevoptab();
}

CWEBDAVFS::CWEBDAVFS(std::string _server, int _port, std::string _username, std::string _password, std::string _path, bool _use_ssl, std::string _name, std::string _mount_name)
	: name(std::move(_name)), mount_name(std::move(_mount_name)), use_ssl(_use_ssl), port(_port), username(std::move(_username)), password(std::move(_password)) {
	std::string srv = trimStr(_server);
	std::string extra_path;

	// Gracefully accept scheme/port/path if the user put them inside `server`
	size_t scheme_pos = srv.find("://");
	if (scheme_pos != std::string::npos) {
		std::string sch = toLowerStr(srv.substr(0, scheme_pos));
		if (sch == "https" || sch == "webdavs" || sch == "davs") {
			use_ssl = true;
		}
		srv = srv.substr(scheme_pos + 3);
	}

	size_t slash_pos = srv.find('/');
	if (slash_pos != std::string::npos) {
		extra_path = srv.substr(slash_pos);
		srv = srv.substr(0, slash_pos);
	}

	if (!srv.empty() && srv.front() == '[') {
		size_t close_br = srv.find(']');
		if (close_br != std::string::npos) {
			host = srv.substr(0, close_br + 1);
			if (port <= 0 && close_br + 1 < srv.size() && srv[close_br + 1] == ':') {
				port = std::atoi(srv.substr(close_br + 2).c_str());
			}
		} else {
			host = srv;
		}
	} else {
		size_t colon_pos = srv.rfind(':');
		if (colon_pos != std::string::npos) {
			host = srv.substr(0, colon_pos);
			if (port <= 0) {
				port = std::atoi(srv.substr(colon_pos + 1).c_str());
			}
		} else {
			host = srv;
		}
	}

	std::string combined_path = trimStr(_path);
	if (combined_path.empty()) {
		combined_path = extra_path;
	}
	if (!combined_path.empty()) {
		std::string norm = normalizePath(combined_path);
		base_remote_path = (norm == "/") ? "" : norm;
	} else {
		base_remote_path = "";
	}

	config_valid = !host.empty();
	if (!config_valid) {
		errormsg = "Invalid WebDAV server configuration";
	}
	initDevoptab();
}

CWEBDAVFS::~CWEBDAVFS() {
#ifdef __SWITCH__
	if (fs_registered) {
		unregister_fs();
		fs_registered = false;
	}
#endif
	is_connected = false;
}

// ============================================================================
// URL Construction & Curl Helpers
// ============================================================================

std::string CWEBDAVFS::getOrigin() const {
	std::string origin = (use_ssl ? "https://" : "http://") + host;
	if (port > 0) {
		bool is_default = (!use_ssl && port == 80) || (use_ssl && port == 443);
		if (!is_default) {
			origin += ":" + std::to_string(port);
		}
	}
	return origin;
}

std::string CWEBDAVFS::buildRemoteUrl(const std::string &internal_path, bool trailing_slash) const {
	std::string norm_int = normalizePath(internal_path);
	std::string full_remote;
	if (norm_int == "/") {
		full_remote = base_remote_path.empty() ? "/" : base_remote_path;
	} else {
		full_remote = base_remote_path + norm_int;
	}

	std::string encoded = encodePath(full_remote);
	if (trailing_slash && (encoded.empty() || encoded.back() != '/')) {
		encoded.push_back('/');
	}
	return getOrigin() + encoded;
}

std::string CWEBDAVFS::translatePath(const char *path) const {
	if (!path || path[0] == '\0') return cwd;

	std::string p(path);
	// Strip mount prefix e.g. "dav0:"
	if (!mount_name.empty() && p.rfind(mount_name, 0) == 0) {
		p = p.substr(mount_name.length());
	} else {
		size_t colon = p.find(':');
		if (colon != std::string::npos) {
			p = p.substr(colon + 1);
		}
	}

	if (p.empty()) {
		return "/";
	}
	if (p[0] != '/') {
		if (cwd == "/") {
			p = "/" + p;
		} else {
			p = cwd + "/" + p;
		}
	}
	return normalizePath(p);
}

void CWEBDAVFS::configureCommonCurl(CURL *curl) const {
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_POSTREDIR, CURL_REDIR_POST_ALL);
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);
	curl_easy_setopt(curl, CURLOPT_TCP_NODELAY, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "NXMP/0.9.4");

	if (!username.empty() || !password.empty()) {
		curl_easy_setopt(curl, CURLOPT_HTTPAUTH, http_auth_mode);
		curl_easy_setopt(curl, CURLOPT_USERNAME, username.c_str());
		curl_easy_setopt(curl, CURLOPT_PASSWORD, password.c_str());
	}
}

bool CWEBDAVFS::performPropfind(const std::string &url, int depth, std::string &response_body, long &http_code, std::string *effective_url_out) {
	auto run_once = [&](long auth_mode, const char *xml_body, std::string &www_auth_out) -> CURLcode {
		response_body.clear();
		http_code = 0;
		www_auth_out.clear();
		if (effective_url_out) {
			effective_url_out->clear();
		}

		CURL *curl = curl_easy_init();
		if (!curl) {
			errormsg = "curl_easy_init failed";
			return CURLE_OUT_OF_MEMORY;
		}

		configureCommonCurl(curl);
		if (!username.empty() || !password.empty()) {
			curl_easy_setopt(curl, CURLOPT_HTTPAUTH, auth_mode);
		}
		curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
		curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PROPFIND");
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, xml_body);
		curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(std::strlen(xml_body)));
		curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, stringWriteCallback);
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);

		auto hdr_cb = +[](char *buffer, size_t size, size_t nitems, void *userdata) -> size_t {
			size_t realsize = size * nitems;
			std::string line(buffer, realsize);
			std::string lower = toLowerStr(line);
			if (lower.rfind("www-authenticate:", 0) == 0) {
				auto *out = static_cast<std::string *>(userdata);
				out->append(lower);
			}
			return realsize;
		};
		curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, hdr_cb);
		curl_easy_setopt(curl, CURLOPT_HEADERDATA, &www_auth_out);

		struct curl_slist *headers = nullptr;
		std::string depth_hdr = "Depth: " + std::to_string(depth);
		headers = curl_slist_append(headers, depth_hdr.c_str());
		headers = curl_slist_append(headers, "Content-Type: application/xml; charset=utf-8");
		headers = curl_slist_append(headers, "Accept: application/xml, text/xml, */*");
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

		CURLcode res = curl_easy_perform(curl);
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
		if (effective_url_out) {
			char *eff_url = nullptr;
			if (curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &eff_url) == CURLE_OK && eff_url) {
				*effective_url_out = eff_url;
			}
		}

		curl_slist_free_all(headers);
		curl_easy_cleanup(curl);
		return res;
	};

	std::string www_auth;
	CURLcode res = run_once(http_auth_mode, PROPFIND_BODY, www_auth);

	// If preemptive Basic auth gets 401 and server offers Digest/NTLM, switch and retry
	if (res == CURLE_OK && http_code == 401 && http_auth_mode == CURLAUTH_BASIC &&
	    (!username.empty() || !password.empty()) &&
	    (www_auth.find("digest") != std::string::npos || www_auth.find("ntlm") != std::string::npos)) {
		http_auth_mode = (www_auth.find("digest") != std::string::npos) ? CURLAUTH_DIGEST : CURLAUTH_ANY;
		res = run_once(http_auth_mode, PROPFIND_BODY, www_auth);
	}

	// Fallback to <D:allprop/> if server rejects explicit <D:prop> list with HTTP 400
	if (res == CURLE_OK && http_code == 400) {
		res = run_once(http_auth_mode, PROPFIND_ALLPROP_BODY, www_auth);
	}

	if (res != CURLE_OK) {
		errormsg = std::string("WebDAV error: ") + curl_easy_strerror(res);
		return false;
	}
	if (http_code == 207 || http_code == 200) {
		return true;
	}

	errormsg = "WebDAV HTTP " + std::to_string(http_code);
	return false;
}

bool CWEBDAVFS::performHead(const std::string &url, struct stat *st, long &http_code) {
	http_code = 0;
	CURL *curl = curl_easy_init();
	if (!curl) return false;

	configureCommonCurl(curl);
	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
	curl_easy_setopt(curl, CURLOPT_FILETIME, 1L);

	CURLcode res = curl_easy_perform(curl);
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

	if (res == CURLE_OK && http_code >= 200 && http_code < 300) {
		curl_off_t cl = -1;
		curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &cl);
		long ft = -1;
		curl_easy_getinfo(curl, CURLINFO_FILETIME, &ft);

		*st = {};
		st->st_mode = S_IFREG | 0644;
		st->st_nlink = 1;
		st->st_uid = 1;
		st->st_gid = 2;
		st->st_size = (cl > 0) ? static_cast<off_t>(cl) : 0;
		if (ft > 0) {
			st->st_mtime = static_cast<time_t>(ft);
			st->st_atime = st->st_mtime;
			st->st_ctime = st->st_mtime;
		}
		curl_easy_cleanup(curl);
		return true;
	}

	curl_easy_cleanup(curl);
	return false;
}

// ============================================================================
// Directory Cache
// ============================================================================

void CWEBDAVFS::cachePut(const std::string &norm_dir, const std::vector<WebDAVDirEntry> &entries) {
	std::scoped_lock lk(cache_mutex);
	dir_cache[norm_dir] = entries;

	auto it = std::find(dir_cache_lru.begin(), dir_cache_lru.end(), norm_dir);
	if (it != dir_cache_lru.end()) {
		dir_cache_lru.erase(it);
	}
	dir_cache_lru.push_back(norm_dir);

	while (dir_cache_lru.size() > MAX_CACHED_DIRS) {
		std::string oldest = dir_cache_lru.front();
		dir_cache_lru.erase(dir_cache_lru.begin());
		dir_cache.erase(oldest);
	}
}

// Returns: 1 = found, -1 = parent dir cached & entry does NOT exist (ENOENT), 0 = parent dir not cached
int CWEBDAVFS::cacheLookup(const std::string &norm_path, struct stat *st) {
	std::scoped_lock lk(cache_mutex);

	size_t last_slash = norm_path.rfind('/');
	std::string parent_dir = (last_slash == 0 || last_slash == std::string::npos) ? "/" : norm_path.substr(0, last_slash);

	auto it = dir_cache.find(parent_dir);
	if (it == dir_cache.end()) {
		return 0;
	}

	for (const auto &entry : it->second) {
		if (entry.fullpathname == norm_path) {
			if (st) {
				*st = entry.st;
			}
			return 1;
		}
	}
	return -1;
}

// ============================================================================
// Connection & Registration
// ============================================================================

bool CWEBDAVFS::CheckConnection() {
	if (!config_valid) {
		return false;
	}
	std::string body;
	long http_code = 0;
	std::string url = buildRemoteUrl("/", true);
	if (performPropfind(url, 0, body, http_code)) {
		is_connected = true;
		errormsg.clear();
		return true;
	}
	// Some servers only allow Depth: 1 on collections
	if (http_code == 400 || http_code == 403 || http_code == 405) {
		if (performPropfind(url, 1, body, http_code)) {
			is_connected = true;
			errormsg.clear();
			return true;
		}
	}
	is_connected = false;
	return false;
}

bool CWEBDAVFS::RegisterFilesystem() {
	if (!CheckConnection()) {
		return false;
	}
	cwd = "/";
#ifdef __SWITCH__
	if (register_fs() == 0) {
		fs_registered = true;
		return true;
	}
	errormsg = "Failed to register WebDAV device";
	return false;
#else
	fs_registered = true;
	return true;
#endif
}

bool CWEBDAVFS::RegisterFilesystem_v2() {
	return RegisterFilesystem();
}

// ============================================================================
// Core Operations
// ============================================================================

bool CWEBDAVFS::listDirectory(const std::string &internal_dir_path, std::vector<WebDAVDirEntry> &out_entries) {
	std::string norm_dir = normalizePath(internal_dir_path);
	std::string url = buildRemoteUrl(norm_dir, true);

	std::string body;
	long http_code = 0;
	std::string effective_url;
	if (!performPropfind(url, 1, body, http_code, &effective_url)) {
		if (norm_dir != "/") {
			std::string url_no_slash = buildRemoteUrl(norm_dir, false);
			if (!performPropfind(url_no_slash, 1, body, http_code, &effective_url)) {
				return false;
			}
		} else {
			return false;
		}
	}

	std::string req_remote = (norm_dir == "/") ? (base_remote_path.empty() ? "/" : base_remote_path) : (base_remote_path + norm_dir);
	std::string eff_remote = effective_url.empty() ? "" : percentDecode(extractPathFromUrlOrHref(effective_url));
	if (!parsePropfindXml(body, req_remote, norm_dir, out_entries, nullptr, eff_remote)) {
		errormsg = "Failed to parse WebDAV PROPFIND XML";
		return false;
	}

	cachePut(norm_dir, out_entries);
	return true;
}

int CWEBDAVFS::statPath(const std::string &internal_path, struct stat *st) {
	if (!st) return -EINVAL;
	std::string norm = normalizePath(internal_path);

	if (norm == "/") {
		*st = {};
		st->st_mode = S_IFDIR | 0755;
		st->st_nlink = 1;
		st->st_uid = 1;
		st->st_gid = 2;
		return 0;
	}

	int cached = cacheLookup(norm, st);
	if (cached == 1) {
		return 0;
	}
	if (cached == -1) {
		return -ENOENT;
	}

	// Not in cache: query server with PROPFIND Depth: 0
	std::string url = buildRemoteUrl(norm, false);
	std::string body;
	long http_code = 0;
	std::string effective_url;
	if (performPropfind(url, 0, body, http_code, &effective_url)) {
		std::vector<WebDAVDirEntry> dummy;
		WebDAVDirEntry self_entry;
		std::string req_remote = base_remote_path + norm;
		std::string eff_remote = effective_url.empty() ? "" : percentDecode(extractPathFromUrlOrHref(effective_url));
		if (parsePropfindXml(body, req_remote, norm, dummy, &self_entry, eff_remote) && self_entry.st.st_mode != 0) {
			*st = self_entry.st;
			return 0;
		}
	} else if (http_code == 404) {
		return -ENOENT;
	}

	// Fallback to HEAD for servers that reject PROPFIND Depth: 0 on files
	if (performHead(url, st, http_code)) {
		return 0;
	}
	if (http_code == 404) {
		return -ENOENT;
	}
	return -EIO;
}

WebDAVFileHandle *CWEBDAVFS::openFileHandle(const std::string &internal_path, int &out_errno) {
	out_errno = 0;
	std::string norm = normalizePath(internal_path);

	struct stat st = {};
	int rc = statPath(norm, &st);
	if (rc < 0) {
		out_errno = -rc;
		return nullptr;
	}
	if (S_ISDIR(st.st_mode)) {
		out_errno = EISDIR;
		return nullptr;
	}

	auto *fh = new WebDAVFileHandle();
	fh->url = buildRemoteUrl(norm, false);
	fh->st = st;
	fh->logical_offset = 0;
	fh->stream_read_offset = 0;
	fh->open_gen = g_webdav_abort_gen.load(std::memory_order_acquire);
	fh->multi = curl_multi_init();
	fh->easy = curl_easy_init();

	if (!fh->multi || !fh->easy) {
		delete fh;
		out_errno = ENOMEM;
		return nullptr;
	}

	return fh;
}

void CWEBDAVFS::abortActiveReads() {
	g_webdav_abort_gen.fetch_add(1, std::memory_order_release);
}

void CWEBDAVFS::closeFileHandle(WebDAVFileHandle *handle) {
	delete handle;
}

off_t CWEBDAVFS::seekFileHandle(WebDAVFileHandle *handle, off_t pos, int whence, int &out_errno) {
	out_errno = 0;
	if (!handle) {
		out_errno = EBADF;
		return -1;
	}

	std::scoped_lock lk(handle->file_mutex);
	off_t fsize = 0;
	{
		std::scoped_lock rlk(handle->ring_mutex);
		fsize = handle->st.st_size;
	}
	off_t base = 0;
	switch (whence) {
		case SEEK_SET:
			base = 0;
			break;
		case SEEK_CUR:
			base = handle->logical_offset;
			break;
		case SEEK_END:
			base = fsize;
			break;
		default:
			out_errno = EINVAL;
			return -1;
	}

	off_t target = base + pos;
	if (target < 0) {
		out_errno = EINVAL;
		return -1;
	}

	handle->logical_offset = target;
	return handle->logical_offset;
}

int CWEBDAVFS::fstatFileHandle(WebDAVFileHandle *handle, struct stat *st) {
	if (!handle || !st) return -EBADF;
	std::scoped_lock lk(handle->file_mutex);
	std::scoped_lock rlk(handle->ring_mutex);
	*st = handle->st;
	return 0;
}

ssize_t CWEBDAVFS::readFileHandle(WebDAVFileHandle *handle, char *ptr, size_t len, int &out_errno) {
	out_errno = 0;
	if (!handle || !ptr) {
		out_errno = EBADF;
		return -1;
	}
	if (len == 0) {
		return 0;
	}

	std::scoped_lock lk(handle->file_mutex);

	if (handle->isAborted()) {
		handle->stopStream();
		out_errno = EINTR;
		return -1;
	}

	{
		std::scoped_lock rlk(handle->ring_mutex);
		if (handle->st.st_size > 0 && handle->logical_offset >= handle->st.st_size) {
			return 0;
		}
	}

	WebDAVAuthSnapshot auth{http_auth_mode, username, password};

	// Align stream position to logical_offset using prefetched ring data whenever possible
	if (handle->stream_active && handle->logical_offset != handle->stream_read_offset) {
		bool handled = false;
		if (handle->logical_offset > handle->stream_read_offset) {
			off_t delta = handle->logical_offset - handle->stream_read_offset;
			size_t discarded = 0;
			bool eof_now = false;
			{
				std::scoped_lock rlk(handle->ring_mutex);
				if (delta <= static_cast<off_t>(handle->ring_count)) {
					discarded = handle->ringDiscardLocked(static_cast<size_t>(delta));
					handle->stream_read_offset += static_cast<off_t>(discarded);
					handled = true;
				} else if (!handle->stream_eof && delta <= static_cast<off_t>(WEBDAV_MAX_SKIP_BYTES)) {
					discarded = handle->ringDiscardLocked(handle->ring_count);
					handle->stream_read_offset += static_cast<off_t>(discarded);
					eof_now = false;
				} else {
					eof_now = true;
				}
			}
			if (handled) {
				handle->ring_cv.notify_one();
			} else if (!eof_now && delta <= static_cast<off_t>(WEBDAV_MAX_SKIP_BYTES)) {
				// Forward skip within threshold: drain prefetched bytes from active stream
				while (handle->stream_read_offset < handle->logical_offset) {
					if (handle->isAborted()) {
						handle->stopStream();
						out_errno = EINTR;
						return -1;
					}
					std::unique_lock<std::mutex> rlk(handle->ring_mutex);
					if (handle->ring_count == 0 && !handle->stream_eof && !handle->stream_error) {
						handle->ring_cv.wait_for(rlk, std::chrono::milliseconds(50), [&]() {
							return handle->isAborted() || handle->ring_count > 0 || handle->stream_eof || handle->stream_error;
						});
					}
					if (handle->isAborted()) {
						rlk.unlock();
						handle->stopStream();
						out_errno = EINTR;
						return -1;
					}
					if (handle->ring_count == 0) {
						break;
					}
					off_t rem = handle->logical_offset - handle->stream_read_offset;
					size_t d = handle->ringDiscardLocked(static_cast<size_t>(std::min<off_t>(rem, static_cast<off_t>(handle->ring_count))));
					handle->stream_read_offset += static_cast<off_t>(d);
					rlk.unlock();
					handle->ring_cv.notify_one();
				}
				handled = (handle->stream_read_offset == handle->logical_offset);
			}
		}

		if (!handled) {
			handle->stopStream();
		}
	}

	if (!handle->stream_active) {
		handle->startStream(handle->logical_offset, auth);
	}

	// Wait until data is ready in ring buffer, EOF, error, or abort
	size_t copied = 0;
	bool is_err = false;
	int err_code = 0;
	{
		std::unique_lock<std::mutex> rlk(handle->ring_mutex);
		while (handle->ring_count == 0 && !handle->stream_eof && !handle->stream_error) {
			if (handle->isAborted()) {
				rlk.unlock();
				handle->stopStream();
				out_errno = EINTR;
				return -1;
			}
			handle->ring_cv.wait_for(rlk, std::chrono::milliseconds(50), [&]() {
				return handle->isAborted() || handle->ring_count > 0 || handle->stream_eof || handle->stream_error;
			});
		}
		if (handle->isAborted()) {
			rlk.unlock();
			handle->stopStream();
			out_errno = EINTR;
			return -1;
		}
		if (handle->ring_count > 0) {
			copied = handle->ringReadLocked(reinterpret_cast<uint8_t *>(ptr), len);
			handle->stream_read_offset += static_cast<off_t>(copied);
			handle->logical_offset += static_cast<off_t>(copied);
		} else if (handle->stream_error) {
			is_err = true;
			err_code = handle->stream_errno ? handle->stream_errno : EIO;
		}
	}

	if (copied > 0) {
		handle->ring_cv.notify_one();
		return static_cast<ssize_t>(copied);
	}

	if (is_err) {
		handle->stopStream();
		out_errno = err_code;
		return -1;
	}

	return 0;
}

// ============================================================================
// Switch Devoptab Callbacks
// ============================================================================

#ifdef __SWITCH__

int CWEBDAVFS::webdavfs_open(struct _reent *r, void *fileStruct, const char *path, int flags, int mode) {
	(void)flags;
	(void)mode;
	auto *priv = static_cast<CWEBDAVFS *>(r->deviceData);
	auto *priv_file = static_cast<CWEBDAVFSFile *>(fileStruct);
	priv_file->handle = nullptr;

	std::string internal_path = priv->translatePath(path);
	if (internal_path.empty()) {
		__errno_r(r) = EINVAL;
		return -1;
	}

	int err = 0;
	WebDAVFileHandle *fh = priv->openFileHandle(internal_path, err);
	if (!fh) {
		__errno_r(r) = (err != 0) ? err : EIO;
		return -1;
	}

	priv_file->handle = fh;
	return 0;
}

int CWEBDAVFS::webdavfs_close(struct _reent *r, void *fd) {
	auto *priv = static_cast<CWEBDAVFS *>(r->deviceData);
	auto *priv_file = static_cast<CWEBDAVFSFile *>(fd);
	if (priv_file && priv_file->handle) {
		priv->closeFileHandle(priv_file->handle);
		priv_file->handle = nullptr;
	}
	return 0;
}

ssize_t CWEBDAVFS::webdavfs_read(struct _reent *r, void *fd, char *ptr, size_t len) {
	auto *priv = static_cast<CWEBDAVFS *>(r->deviceData);
	auto *priv_file = static_cast<CWEBDAVFSFile *>(fd);
	if (!priv_file || !priv_file->handle) {
		__errno_r(r) = EBADF;
		return -1;
	}

	int err = 0;
	ssize_t n = priv->readFileHandle(priv_file->handle, ptr, len, err);
	if (n < 0) {
		__errno_r(r) = (err != 0) ? err : EIO;
	}
	return n;
}

off_t CWEBDAVFS::webdavfs_seek(struct _reent *r, void *fd, off_t pos, int dir) {
	auto *priv = static_cast<CWEBDAVFS *>(r->deviceData);
	auto *priv_file = static_cast<CWEBDAVFSFile *>(fd);
	if (!priv_file || !priv_file->handle) {
		__errno_r(r) = EBADF;
		return -1;
	}

	int err = 0;
	off_t ret = priv->seekFileHandle(priv_file->handle, pos, dir, err);
	if (ret < 0) {
		__errno_r(r) = (err != 0) ? err : EINVAL;
	}
	return ret;
}

int CWEBDAVFS::webdavfs_fstat(struct _reent *r, void *fd, struct stat *st) {
	auto *priv = static_cast<CWEBDAVFS *>(r->deviceData);
	auto *priv_file = static_cast<CWEBDAVFSFile *>(fd);
	if (!priv_file || !priv_file->handle) {
		__errno_r(r) = EBADF;
		return -1;
	}

	int rc = priv->fstatFileHandle(priv_file->handle, st);
	if (rc < 0) {
		__errno_r(r) = -rc;
		return -1;
	}
	return 0;
}

int CWEBDAVFS::webdavfs_stat(struct _reent *r, const char *file, struct stat *st) {
	auto *priv = static_cast<CWEBDAVFS *>(r->deviceData);
	std::string internal_path = priv->translatePath(file);
	if (internal_path.empty()) {
		__errno_r(r) = EINVAL;
		return -1;
	}

	int rc = priv->statPath(internal_path, st);
	if (rc < 0) {
		__errno_r(r) = -rc;
		return -1;
	}
	return 0;
}

int CWEBDAVFS::webdavfs_chdir(struct _reent *r, const char *name) {
	auto *priv = static_cast<CWEBDAVFS *>(r->deviceData);
	if (!name) {
		__errno_r(r) = EINVAL;
		return -1;
	}
	priv->cwd = priv->translatePath(name);
	return 0;
}

DIR_ITER *CWEBDAVFS::webdavfs_diropen(struct _reent *r, DIR_ITER *dirState, const char *path) {
	auto *priv = static_cast<CWEBDAVFS *>(r->deviceData);
	auto *priv_dir = static_cast<CWEBDAVFSDir *>(dirState->dirStruct);
	priv_dir->handle = nullptr;

	std::string internal_path = priv->translatePath(path);
	auto *dh = new WebDAVDirHandle();
	if (!priv->listDirectory(internal_path, dh->entries)) {
		delete dh;
		__errno_r(r) = EIO;
		return nullptr;
	}
	dh->diridx = 0;
	priv_dir->handle = dh;
	return dirState;
}

int CWEBDAVFS::webdavfs_dirreset(struct _reent *r, DIR_ITER *dirState) {
	auto *priv_dir = static_cast<CWEBDAVFSDir *>(dirState->dirStruct);
	if (!priv_dir || !priv_dir->handle) {
		__errno_r(r) = EBADF;
		return -1;
	}
	priv_dir->handle->diridx = 0;
	return 0;
}

int CWEBDAVFS::webdavfs_dirnext(struct _reent *r, DIR_ITER *dirState, char *filename, struct stat *filestat) {
	auto *priv_dir = static_cast<CWEBDAVFSDir *>(dirState->dirStruct);
	if (!priv_dir || !priv_dir->handle) {
		__errno_r(r) = EBADF;
		return -1;
	}

	WebDAVDirHandle *dh = priv_dir->handle;
	if (dh->diridx >= dh->entries.size()) {
		__errno_r(r) = ENOENT;
		return -1;
	}

	const WebDAVDirEntry &entry = dh->entries[dh->diridx++];
	std::memset(filename, 0, NAME_MAX + 1);
	std::strncpy(filename, entry.name.c_str(), NAME_MAX);
	if (filestat) {
		*filestat = entry.st;
	}
	return 0;
}

int CWEBDAVFS::webdavfs_dirclose(struct _reent *r, DIR_ITER *dirState) {
	(void)r;
	auto *priv_dir = static_cast<CWEBDAVFSDir *>(dirState->dirStruct);
	if (priv_dir && priv_dir->handle) {
		delete priv_dir->handle;
		priv_dir->handle = nullptr;
	}
	return 0;
}

int CWEBDAVFS::webdavfs_statvfs(struct _reent *r, const char *path, struct statvfs *buf) {
	(void)r;
	(void)path;
	if (!buf) {
		__errno_r(r) = EINVAL;
		return -1;
	}
	*buf = {};
	buf->f_bsize = 4096;
	buf->f_frsize = 4096;
	buf->f_namemax = NAME_MAX;
	return 0;
}

int CWEBDAVFS::webdavfs_lstat(struct _reent *r, const char *file, struct stat *st) {
	return webdavfs_stat(r, file, st);
}

#endif // __SWITCH__
