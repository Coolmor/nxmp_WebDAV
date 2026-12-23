#ifndef WEBDAVFS_DEVOPTAB_H
#define WEBDAVFS_DEVOPTAB_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <curl/curl.h>

#ifdef __SWITCH__
#include <sys/dirent.h>
#include <sys/iosupport.h>
#include <sys/param.h>
#include <switch.h>
#endif

struct WebDAVUrlInfo {
	std::string scheme;
	bool use_ssl = false;
	std::string host;
	int port = 0;
	std::string username;
	std::string password;
	std::string path; // decoded, normalized ("" for root, or "/dav")
	bool valid = false;
};

struct WebDAVDirEntry {
	std::string name;
	std::string fullpathname; // normalized internal path, e.g. "/Movies/test.mkv"
	struct stat st = {};
};

struct WebDAVFileHandle;
struct WebDAVDirHandle;

class CWEBDAVFS {
public:
	CWEBDAVFS(std::string _url, std::string _name, std::string _mount_name);
	CWEBDAVFS(std::string _server, int _port, std::string _username, std::string _password, std::string _path, bool _use_ssl, std::string _name, std::string _mount_name);
	~CWEBDAVFS();

	std::string name;
	std::string mount_name;
	std::string errormsg;
	bool is_connected = false;
	bool fs_registered = false;

	bool CheckConnection();
	bool RegisterFilesystem();
	bool RegisterFilesystem_v2();

	// Static helpers (also unit-testable on host)
	static bool parseWebDAVUrl(const std::string &url, WebDAVUrlInfo &out);
	static std::string percentDecode(const std::string &in);
	static std::string encodePath(const std::string &decoded_path);
	static std::string normalizePath(const std::string &p);
	static bool parsePropfindXml(const std::string &xml, const std::string &requested_remote_path, const std::string &internal_dir_path, std::vector<WebDAVDirEntry> &out_entries, WebDAVDirEntry *self_entry = nullptr, const std::string &effective_remote_path = "");

	// Core WebDAV operations (usable both from devoptab and host tests)
	bool listDirectory(const std::string &internal_dir_path, std::vector<WebDAVDirEntry> &out_entries);
	int statPath(const std::string &internal_path, struct stat *st);
	WebDAVFileHandle *openFileHandle(const std::string &internal_path, int &out_errno);
	void closeFileHandle(WebDAVFileHandle *handle);
	ssize_t readFileHandle(WebDAVFileHandle *handle, char *ptr, size_t len, int &out_errno);
	off_t seekFileHandle(WebDAVFileHandle *handle, off_t pos, int whence, int &out_errno);
	int fstatFileHandle(WebDAVFileHandle *handle, struct stat *st);
	static void abortActiveReads();

	std::string buildRemoteUrl(const std::string &internal_path, bool trailing_slash = false) const;
	std::string getOrigin() const;
	std::string getBaseRemotePath() const { return base_remote_path; }

#ifdef __SWITCH__
	int unregister_fs() const {
		return RemoveDevice(this->mount_name.data());
	}

	int register_fs() const {
		auto id = FindDevice(this->mount_name.data());
		if (id < 0) {
			id = AddDevice(&this->devoptab);
		}
		if (id < 0)
			return id;
		return 0;
	}

	static int       webdavfs_open     (struct _reent *r, void *fileStruct, const char *path, int flags, int mode);
	static int       webdavfs_close    (struct _reent *r, void *fd);
	static ssize_t   webdavfs_read     (struct _reent *r, void *fd, char *ptr, size_t len);
	static off_t     webdavfs_seek     (struct _reent *r, void *fd, off_t pos, int dir);
	static int       webdavfs_fstat    (struct _reent *r, void *fd, struct stat *st);
	static int       webdavfs_stat     (struct _reent *r, const char *file, struct stat *st);
	static int       webdavfs_chdir    (struct _reent *r, const char *name);
	static DIR_ITER *webdavfs_diropen  (struct _reent *r, DIR_ITER *dirState, const char *path);
	static int       webdavfs_dirreset (struct _reent *r, DIR_ITER *dirState);
	static int       webdavfs_dirnext  (struct _reent *r, DIR_ITER *dirState, char *filename, struct stat *filestat);
	static int       webdavfs_dirclose (struct _reent *r, DIR_ITER *dirState);
	static int       webdavfs_statvfs  (struct _reent *r, const char *path, struct statvfs *buf);
	static int       webdavfs_lstat    (struct _reent *r, const char *file, struct stat *st);
#endif

private:
	void initDevoptab();
	void configureCommonCurl(CURL *curl) const;
	bool performPropfind(const std::string &url, int depth, std::string &response_body, long &http_code, std::string *effective_url_out = nullptr);
	bool performHead(const std::string &url, struct stat *st, long &http_code);
	std::string translatePath(const char *path) const;
	void cachePut(const std::string &norm_dir, const std::vector<WebDAVDirEntry> &entries);
	int cacheLookup(const std::string &norm_path, struct stat *st);

	bool use_ssl = false;
	std::string host;
	int port = 0;
	std::string username;
	std::string password;
	std::string base_remote_path; // "" for root, or "/dav"
	long http_auth_mode = CURLAUTH_BASIC;
	bool config_valid = false;

	std::string cwd = "/";
	std::mutex cache_mutex;
	std::unordered_map<std::string, std::vector<WebDAVDirEntry>> dir_cache;
	std::vector<std::string> dir_cache_lru;
	static constexpr size_t MAX_CACHED_DIRS = 32;

	// POD wrappers for newlib devoptab (newlib does not run C++ constructors/destructors)
	struct CWEBDAVFSFile {
		WebDAVFileHandle *handle;
	};

	struct CWEBDAVFSDir {
		WebDAVDirHandle *handle;
	};

#ifdef __SWITCH__
protected:
	devoptab_t devoptab = {};
#endif
};

#endif
