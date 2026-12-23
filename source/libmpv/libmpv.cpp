#include <iomanip>
#include <sstream>
#include "libmpv.h"
#include "utils.h"
#include "SwitchSys.h"
#include "subfonts.h"
#include "webdavfs.h"

#ifdef __SWITCH__
extern bool g_application_mode;
#endif


bool codecSort(const decoderlist_struct &a, const decoderlist_struct &b) {

		return Utility::str_tolower(a.codecname) < Utility::str_tolower(b.codecname);
}

static std::string isoLangDisplayName(const std::string &code) {
	std::string c = Utility::str_tolower(code);
	if (c == "zho" || c == "chi" || c == "zh") return "Chinese";
	if (c == "cmn") return "Mandarin";
	if (c == "yue") return "Cantonese";
	if (c == "eng" || c == "en") return "English";
	if (c == "jpn" || c == "ja") return "Japanese";
	if (c == "kor" || c == "ko") return "Korean";
	if (c == "fra" || c == "fre" || c == "fr") return "French";
	if (c == "deu" || c == "ger" || c == "de") return "German";
	if (c == "spa" || c == "es") return "Spanish";
	if (c == "ita" || c == "it") return "Italian";
	if (c == "rus" || c == "ru") return "Russian";
	if (c == "por" || c == "pt") return "Portuguese";
	if (c == "ara" || c == "ar") return "Arabic";
	if (c == "tha" || c == "th") return "Thai";
	if (c == "vie" || c == "vi") return "Vietnamese";
	if (c == "nld" || c == "dut" || c == "nl") return "Dutch";
	if (c == "pol" || c == "pl") return "Polish";
	if (c == "swe" || c == "sv") return "Swedish";
	if (c == "nor" || c == "no") return "Norwegian";
	if (c == "dan" || c == "da") return "Danish";
	if (c == "fin" || c == "fi") return "Finnish";
	if (c == "tur" || c == "tr") return "Turkish";
	if (c == "ind" || c == "id") return "Indonesian";
	if (c == "msa" || c == "may" || c == "ms") return "Malay";
	if (c == "hin" || c == "hi") return "Hindi";
	if (c == "heb" || c == "he") return "Hebrew";
	if (c == "ces" || c == "cze" || c == "cs") return "Czech";
	if (c == "hun" || c == "hu") return "Hungarian";
	if (c == "ron" || c == "rum" || c == "ro") return "Romanian";
	if (c == "ell" || c == "gre" || c == "el") return "Greek";
	if (c == "ukr" || c == "uk") return "Ukrainian";
	return "";
}


libMpv::libMpv(const std::string &configDir) {

	handle = mpv_create();
    if (!handle) {
        NXLOG::ERRORLOG("MPV Error Create Handle\n");
        return;
    }
	
	NXLOG::DEBUGLOG("MPV Handle Created\n");
	mpv_set_option_string(handle, "config", "yes");
	mpv_set_option_string(handle, "config-dir", configDir.c_str());
	mpv_set_option_string(handle, "terminal", "yes");
	if(NXLOG::loglevel == 0){
		mpv_set_option_string(handle, "msg-level", "all=no");
	}else{
		mpv_set_option_string(handle, "msg-level", "all=v,vd=trace,vo=trace");
	}
	mpv_set_option_string(handle, "vd-lavc-threads", "4");
	//mpv_set_option_string(handle, "vd-lavc-skiploopfilter", "all");
	mpv_set_option_string(handle, "audio-channels", "stereo");
	mpv_set_option_string(handle, "video-timing-offset", "0");
	mpv_set_option_string(handle, "osd-bar-align-y", "0.9");
	mpv_set_option_string(handle, "fbo-format", "rgb10_a2");
	mpv_set_option_string(handle, "volume-max", "200");
	mpv_set_option_string(handle, "vd-lavc-dr", "yes");
	//default Font Style
	mpv_set_option_string(handle, "sub-border-size", "3");
	mpv_set_option_string(handle, "sub-shadow-offset", "1");
	mpv_set_option_string(handle, "sub-shadow-color", "0.0/0.0/0.0/0.25");
	
	// CJK subtitle fonts: libass on Switch has no system font provider, so export the
	// Switch shared fonts (zh-CN/zh-TW/Std/KO) and use them as default + fallback family.
	// Users can still override sub-font in mpv/mpv.conf or drop extra fonts into the fonts dir.
	{
		bool fontsOk = SubFonts::ensureSubtitleFonts();
		NXLOG::DEBUGLOG("SubFonts: system fonts export %s\n", fontsOk ? "ok" : "failed");
		const char *fontOpts[][2] = {
			{"sub-fonts-dir", SubFonts::FONTS_DIR},
			{"osd-fonts-dir", SubFonts::FONTS_DIR},
			{"sub-font", SubFonts::FAMILY},
			{"osd-font", SubFonts::FAMILY},
			{"embeddedfonts", "yes"},
		};
		for (auto &o : fontOpts) {
			int err = mpv_set_option_string(handle, o[0], o[1]);
			if (err < 0) NXLOG::DEBUGLOG("MPV option %s failed: %s\n", o[0], mpv_error_string(err));
		}
	}
	
	mpv_set_option_string(handle, "reset-on-next-file", "pause");
	
	mpv_set_option_string(handle, "interpolation", "no");
	mpv_set_option_string(handle, "scale", "linear");
	mpv_set_option_string(handle, "user-agent","Mozilla/5.0 (X11; Linux x86_64; rv:49.0) Gecko/20100101 Firefox/49.0");

	
	mpv_set_option_string(handle, "image-display-duration", "inf");

	mpv_set_option_string(handle, "hdr-compute-peak", "no");
	mpv_set_option_string(handle, "cache", "yes");
	mpv_set_option_string(handle, "cache-on-disk", "no");
	mpv_set_option_string(handle, "demuxer-seekable-cache", "yes");
	{
		bool full_mem = true;
#ifdef __SWITCH__
		full_mem = g_application_mode;
#endif
		int readahead = configini->getDemuxCache(false);
		if (full_mem) {
			mpv_set_option_string(handle, "demuxer-max-bytes", "200MiB");
			mpv_set_option_string(handle, "demuxer-max-back-bytes", "32MiB");
			mpv_set_option_string(handle, "stream-buffer-size", "1MiB");
			mpv_set_option_string(handle, "cache-pause", "yes");
			mpv_set_option_string(handle, "cache-pause-initial", "yes");
			mpv_set_option_string(handle, "cache-pause-wait", "3");
			if (readahead < 60) readahead = 60;
		} else {
			mpv_set_option_string(handle, "demuxer-max-bytes", "64MiB");
			mpv_set_option_string(handle, "demuxer-max-back-bytes", "16MiB");
			mpv_set_option_string(handle, "stream-buffer-size", "512KiB");
			mpv_set_option_string(handle, "cache-pause", "yes");
			mpv_set_option_string(handle, "cache-pause-initial", "yes");
			mpv_set_option_string(handle, "cache-pause-wait", "2");
			if (readahead < 30) readahead = 30;
		}
		mpv_set_option_string(handle, "demuxer-readahead-secs", std::to_string(readahead).c_str());
	}
	
	
	/* FIX FOR HIGH GPU LOAD WITH MPV > 0.36 */
	
	mpv_set_property_string(handle, "vo", "libmpv");
	
	mpv_set_option_string(handle, "correct-downscaling", "no");
	mpv_set_option_string(handle, "linear-downscaling", "no");
	mpv_set_option_string(handle, "sigmoid-upscaling", "no");

	
	mpv_set_option_string(handle, "scale", "bilinear");     
	mpv_set_option_string(handle, "dscale", "bilinear");     
	mpv_set_option_string(handle, "cscale", "bilinear");
	mpv_set_option_string(handle, "tscale", "oversample");   

	// Disabilita HDR compute peak se non necessario
	mpv_set_option_string(handle, "hdr-compute-peak", "no");
	
	
	/* END FIX FOR HIGH GPU LOAD WITH MPV > 0.36 */

	// Ottimizzazioni specifiche per GPU mobile
	mpv_set_option_string(handle, "dither-depth", "no");     // Risparmia GPU
	mpv_set_option_string(handle, "deband", "no");           // Molto pesante

	if(configini->getHWDec(false)){

		mpv_set_option_string(handle, "hwdec", "nvtegra");

		mpv_set_option_string(handle, "hwdec-codecs", "mpeg1video,mpeg2video,mpeg4,vc1,wmv3,h264,hevc,vp8,vp9,mjpeg");
	
	}
	
	
	mpv_set_option_string(handle, "ao", "hos");
	

	
	if(configini->getUseAlang(false)){
		std::string alangstring = Utility::getLanguages()[configini->getAlang(false)].lang3 + std::string(",") + Utility::getLanguages()[configini->getAlang(false)].lang2 + std::string(",eng,en");
		mpv_set_option_string(handle, "alang", alangstring.c_str());
	}

	//Slang
	if(configini->getUseSlang(false)){
		std::string slangstring = Utility::getLanguages()[configini->getSlang(false)].lang3 + std::string(",") + Utility::getLanguages()[configini->getSlang(false)].lang2 + std::string(",eng,en");
		mpv_set_option_string(handle, "slang", slangstring.c_str());
	}
	//End Slang

	
	NXLOG::DEBUGLOG("MPV Handle initialize\n");
    int res = mpv_initialize(handle);
    if (res) {
        NXLOG::ERRORLOG("libmpv_initialize: %s\n", mpv_error_string(res));
        mpv_terminate_destroy(handle);
        return;
    }

	mpv_observe_property(handle, 0, "pause", MPV_FORMAT_FLAG);

	mpv_version = mpv_get_property_string(handle, "mpv-version");
	ffmpeg_version = mpv_get_property_string(handle, "ffmpeg-version");
		
	mpv_node node;
    mpv_get_property(handle, "decoder-list", MPV_FORMAT_NODE, &node);
    if (node.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < node.u.list->num; i++) {
            if (node.u.list->values[i].format == MPV_FORMAT_NODE_MAP) {
				decoderlist_struct decoderentry{};
				for (int n = 0; n < node.u.list->values[i].u.list->num; n++) {
					std::string key = node.u.list->values[i].u.list->keys[n];
					if (key == "codec") {
						decoderentry.codecname = node.u.list->values[i].u.list->values[n].u.string;
					}
					if (key == "description") {
						decoderentry.codecdesc = node.u.list->values[i].u.list->values[n].u.string;
					}
				}
				decoderlist.push_back(decoderentry);
				
			}
			
		}
		
	}
	
	std::sort(decoderlist.begin(),decoderlist.end(),codecSort);
	
	
	NXLOG::DEBUGLOG("MPV Init Completed\n");
	
}

void libMpv::loadFile(std::string _path, std::string _resumePath){
	
	if(!Stopped()){
		
		if(fileinfo != nullptr){
			delete fileinfo;
			fileinfo = nullptr;
		}
		fileinfo = new fileInfo();
	}else{
		if(fileinfo != nullptr){
			delete fileinfo;
			fileinfo = nullptr;
		}
		fileinfo = new fileInfo();
	}
	
	
	fileinfo->path = _path;
	fileinfo->resumePath = _resumePath.empty() ? _path : _resumePath;
	stopped_state.store(false);
	paused_state.store(false);
	const char *cmd[] = {"loadfile",  _path.c_str(), NULL};
	mpv_command_async(handle, 0, cmd);
//	mpv_wait_async_requests(handle);
	
	setLoop(false);
	initSize = configini->getSubFontSize(false);
	setSubFontSize(configini->getSubFontSize(false),false);
	initScale = configini->getSubFontScale(false);
	setSubScaleSize(configini->getSubFontScale(false),false);
	setSubFontColor(configini->getSubFontColorHex(false));
	setSubBorderColor(configini->getSubBorderColorHex(false));
	setOcState();
}

void libMpv::loadDVD(std::string _path){
	
	if(!Stopped()){
		
		if(fileinfo != nullptr){
			delete fileinfo;
			fileinfo = nullptr;
		}
		fileinfo = new fileInfo();
	}else{
		if(fileinfo != nullptr){
			delete fileinfo;
			fileinfo = nullptr;
		}
		fileinfo = new fileInfo();
	}
	
	
	fileinfo->path = _path;
	stopped_state.store(false);
	paused_state.store(false);
	
	 if (mpv_set_option_string(handle, "dvd-device", _path.c_str()) < 0) {
		 
	 }
	
	const char *cmd[] = {"loadfile", "dvd://", NULL};
	mpv_command_async(handle, 0, cmd);
//	mpv_wait_async_requests(handle);
	
	setLoop(false);
	initSize = configini->getSubFontSize(false);
	setSubFontSize(configini->getSubFontSize(false),false);
	initScale = configini->getSubFontScale(false);
	setSubScaleSize(configini->getSubFontScale(false),false);
	setSubFontColor(configini->getSubFontColorHex(false));
	setSubBorderColor(configini->getSubBorderColorHex(false));
	setOcState();
}

void libMpv::loadFileLive(std::string _path,std::string _changename){
	if(!Stopped()){
		resetFileInfo();
	}else{
		if(fileinfo != nullptr){
			delete fileinfo;
			fileinfo = nullptr;
		}
	}
	fileinfo = new fileInfo();
	fileinfo->path = _path;
	fileinfo->playbackInfo.title = _changename;
	fileinfo->playbackInfo.islive = true;
	stopped_state.store(false);
	paused_state.store(false);
	
	
	
	const char *cmd[] = {"loadfile",  _path.c_str(), NULL};
	mpv_command_async(handle, 0, cmd);
	setLoop(false);
	initSize = configini->getSubFontSize(false);
	setSubFontSize(configini->getSubFontSize(false),false);
	initScale = configini->getSubFontScale(false);
	setSubScaleSize(configini->getSubFontScale(false),false);
	setSubFontColor(configini->getSubFontColorHex(false));
	setSubBorderColor(configini->getSubBorderColorHex(false));
	setOcState();
}

void libMpv::setOcState()
{	
	if(configini->getUseOc(false))
	{
		NXLOG::DEBUGLOG("\nOC Enabled\n");
		clockoc = true;					
		SwitchSys::maxClock();
	}
	else
	{
		NXLOG::DEBUGLOG("\nOC Disabled\n");	
		clockoc = false;					
		SwitchSys::defaultClock(SwitchSys::stock_cpu_clock, SwitchSys::stock_gpu_clock, SwitchSys::stock_emc_clock); 

	}
}

int64_t libMpv::getPosition() {
	int64_t position = 0;
	mpv_get_property(handle, "playback-time", MPV_FORMAT_INT64, &position);
	return position;
}

int64_t libMpv::getDuration() {
    int64_t duration = 0;
    mpv_get_property(handle, "duration", MPV_FORMAT_INT64, &duration);
    return duration;
}

int libMpv::getFileInfoPerc() {
	if(fileinfo != nullptr && fileinfo->playbackInfo.duration > 0){
		return (int)(((double)((double)fileinfo->playbackInfo.position/(double)fileinfo->playbackInfo.duration))*100.0)+0.5f;
	}
	return 0;
}

int64_t libMpv::getVideoBitrate(){
	double vbitrate;
	mpv_get_property(handle, "video-bitrate", MPV_FORMAT_DOUBLE, &vbitrate);
	return vbitrate;
}

double libMpv::getAudioBitrate(){
	double abitrate;
	mpv_get_property(handle, "audio-bitrate", MPV_FORMAT_DOUBLE, &abitrate);
	return abitrate;
}

double libMpv::getFPS(){
	double myfps;
	mpv_get_property(handle, "estimated-vf-fps", MPV_FORMAT_DOUBLE, &myfps);
	return myfps;
}


void libMpv::Pause() {
	paused_state.store(true);
	int flag = 1;
	mpv_set_property_async(handle, 0, "pause", MPV_FORMAT_FLAG, &flag);
}

void libMpv::Resume() {
	paused_state.store(false);
	int flag = 0;
	mpv_set_property_async(handle, 0, "pause", MPV_FORMAT_FLAG, &flag);
}

void libMpv::Stop() {
	stopped_state.store(true);
	paused_state.store(false);
	CWEBDAVFS::abortActiveReads();
	clearShader();
	const char *cmd[] = {"stop", NULL};
	mpv_command_async(handle, 0, cmd);
	clockoc = false;
	SwitchSys::defaultClock(SwitchSys::stock_cpu_clock, SwitchSys::stock_gpu_clock, SwitchSys::stock_emc_clock);
}
	
void libMpv::seek(double position,bool osd) {
	if(position <=0)position = 0;
	std::string posStr = std::to_string(position);
	if(osd){
		const char *cmd[] = {"seek", posStr.c_str(), "absolute", NULL};
		mpv_command_async(handle, 0, cmd);
	}else{
		const char *cmd[] = {"no-osd", "seek", posStr.c_str(), "absolute", NULL};
		mpv_command_async(handle, 0, cmd);
	}
}

bool libMpv::Stopped(){
	return stopped_state.load();
}

bool libMpv::Paused(){
	return paused_state.load();
}

void libMpv::setPausedState(bool p){
	paused_state.store(p);
}

void libMpv::setStoppedState(bool s){
	stopped_state.store(s);
}

std::vector<decoderlist_struct> libMpv::getDecoderList(){
	return decoderlist;
}

mpv_handle *libMpv::getHandle() {
    return handle;
}

mpv_render_context *libMpv::getContext() {
    return context;
}

fileInfo *libMpv::getFileInfo(){
	return fileinfo;
}

int64_t libMpv::getVideoWidth(){
	int64_t ret = 0;
	mpv_get_property(handle, "width", MPV_FORMAT_INT64, &ret);
	return ret;
}

int64_t libMpv::getVideoHeight(){
	int64_t ret = 0;
	mpv_get_property(handle, "height", MPV_FORMAT_INT64, &ret);
	return ret;
}

std::string libMpv::getVideoCodec(){
	return mpv_get_property_string(handle, "video-codec");
}

std::string libMpv::getAudioCodec(){
	return mpv_get_property_string(handle, "audio-codec");
}

std::string libMpv::getAudioSampleRate(){
	return mpv_get_property_string(handle, "audio-samplerate");
}

std::string libMpv::getAudioChannels(){
	return mpv_get_property_string(handle, "audio-channels");
}



void libMpv::getfileInfo() {
	
	
	std::vector<fileInfo::Track> streams;
	mpv_node node;
    mpv_get_property(handle, "track-list", MPV_FORMAT_NODE, &node);
    if (node.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < node.u.list->num; i++) {
            if (node.u.list->values[i].format == MPV_FORMAT_NODE_MAP) {
                fileInfo::Track stream{};
				for (int n = 0; n < node.u.list->values[i].u.list->num; n++) {
                    std::string key = node.u.list->values[i].u.list->keys[n];
					if(key == "albumart"){
						if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_FLAG) {
							stream.albumart = node.u.list->values[i].u.list->values[n].u.flag;
						}
					}
                    if (key == "type") {
                        if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_STRING) {
                            stream.type = node.u.list->values[i].u.list->values[n].u.string;
                        }
                    } else if (key == "id") {
                        if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_INT64) {
                            stream.id = (int) node.u.list->values[i].u.list->values[n].u.int64;
                        }
                    } else if (key == "demux-id") {
                        if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_INT64) {
                            stream.demux_id = (int) node.u.list->values[i].u.list->values[n].u.int64;
                        }
                    } else if (key == "title") {
                        if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_STRING) {
                            stream.title = node.u.list->values[i].u.list->values[n].u.string;
                        }
                    } else if (key == "lang") {
                        if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_STRING) {
                            stream.language = node.u.list->values[i].u.list->values[n].u.string;
                        }
                    } else if (key == "codec") {
                        if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_STRING) {
                            stream.codec = node.u.list->values[i].u.list->values[n].u.string;
                        }
                    } else if (key == "demux-w") {
                        if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_INT64) {
                            stream.width = (int) node.u.list->values[i].u.list->values[n].u.int64;
                        }
                    } else if (key == "demux-h") {
                        if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_INT64) {
                            stream.height = (int) node.u.list->values[i].u.list->values[n].u.int64;
                        }
                    } else if (key == "demux-samplerate") {
                        if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_INT64) {
                            stream.sample_rate = (int) node.u.list->values[i].u.list->values[n].u.int64;
                        }
                    } else if (key == "demux-channel-count") {
                        if (node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_INT64) {
                            stream.channels = (int) node.u.list->values[i].u.list->values[n].u.int64;
                        }
                    } else if (key == "selected") {
						stream.selected = (bool)node.u.list->values[i].u.list->values[n].u.flag;
					} else if (key == "external" && node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_FLAG) {
						stream.external = (node.u.list->values[i].u.list->values[n].u.flag != 0);
					} else if (key == "external-filename" && node.u.list->values[i].u.list->values[n].format == MPV_FORMAT_STRING && node.u.list->values[i].u.list->values[n].u.string) {
						stream.externalPath = node.u.list->values[i].u.list->values[n].u.string;
					}
                }
                streams.push_back(stream);
            }
        }
    }
	
	std::vector<fileInfo::Chapter> chapters;
	mpv_node chapternode;
    mpv_get_property(handle, "chapter-list", MPV_FORMAT_NODE, &chapternode);
	if (chapternode.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < chapternode.u.list->num; i++) {
            if (chapternode.u.list->values[i].format == MPV_FORMAT_NODE_MAP) {
				fileInfo::Chapter chapter{};
				for (int n = 0; n < chapternode.u.list->values[i].u.list->num; n++) {
					std::string key = chapternode.u.list->values[i].u.list->keys[n];
					if (key == "title") {
						if (chapternode.u.list->values[i].u.list->values[n].format == MPV_FORMAT_STRING) {
							chapter.title = chapternode.u.list->values[i].u.list->values[n].u.string;
						}
						
					}
					else if (key == "time") {
						if (chapternode.u.list->values[i].u.list->values[n].format == MPV_FORMAT_DOUBLE) {
							chapter.time = (double) chapternode.u.list->values[i].u.list->values[n].u.double_;
						}
						
					}
					
				}
				chapters.push_back(chapter);
				
			}
			
		}
		
	}
	
	
	
	fileInfo::Track dummysubstream{};
	dummysubstream.id = -1;
	dummysubstream.title = "None";
	fileinfo->subtitles.push_back(dummysubstream);
	
	
	size_t embAudioIdx = 0;
	size_t embSubIdx = 0;
	for (auto &stream: streams) {
        if (stream.type == "video") {
            fileinfo->videos.push_back(stream);
			if(stream.selected){
				fileinfo->playbackInfo.vid_id = stream.id;
			}
        } else if (stream.type == "audio") {
			if (!stream.external) {
				if (stream.language.empty() || stream.language == "N/A") {
					auto it = fileinfo->bdmvPidLangs.find(stream.demux_id);
					if (it != fileinfo->bdmvPidLangs.end() && !it->second.empty()) {
						stream.language = it->second;
					} else if (embAudioIdx < fileinfo->bdmvAudioLangs.size() && !fileinfo->bdmvAudioLangs[embAudioIdx].empty()) {
						stream.language = fileinfo->bdmvAudioLangs[embAudioIdx];
					}
				}
				embAudioIdx++;
				if (stream.title.empty() || stream.title == "Unknown") {
					if (!stream.language.empty() && stream.language != "N/A") {
						std::string friendly = isoLangDisplayName(stream.language);
						stream.title = friendly.empty() ? Utility::toUpper(stream.language) : friendly;
					} else if (!stream.codec.empty()) {
						stream.title = stream.codec;
					}
				}
			}
            fileinfo->audios.push_back(stream);
			if(stream.selected){
				fileinfo->playbackInfo.aud_id = stream.id;
			}
        } else if (stream.type == "sub") {
			if (stream.external) {
				if ((stream.title.empty() || stream.title == "Unknown") && !stream.externalPath.empty()) {
					size_t slash = stream.externalPath.find_last_of("/\\");
					stream.title = (slash != std::string::npos) ? stream.externalPath.substr(slash + 1) : stream.externalPath;
				}
				if (stream.language.empty() || stream.language == "N/A") {
					stream.language = "External";
				}
			} else {
				if (stream.language.empty() || stream.language == "N/A") {
					auto it = fileinfo->bdmvPidLangs.find(stream.demux_id);
					if (it != fileinfo->bdmvPidLangs.end() && !it->second.empty()) {
						stream.language = it->second;
					} else if (embSubIdx < fileinfo->bdmvSubLangs.size() && !fileinfo->bdmvSubLangs[embSubIdx].empty()) {
						stream.language = fileinfo->bdmvSubLangs[embSubIdx];
					}
				}
				embSubIdx++;
				if (stream.title.empty() || stream.title == "Unknown") {
					if (!stream.language.empty() && stream.language != "N/A") {
						std::string friendly = isoLangDisplayName(stream.language);
						stream.title = friendly.empty() ? Utility::toUpper(stream.language) : friendly;
					} else if (!stream.codec.empty()) {
						stream.title = stream.codec;
					}
				}
			}
            fileinfo->subtitles.push_back(stream);
			if(stream.selected){
				fileinfo->playbackInfo.sub_id = stream.id;
			}
        }
    }
	
	for (auto &chapter: chapters) {
		fileinfo->chapters.push_back(chapter);
	}
	
	if(fileinfo->videos.size() == 0){
		//printf("AUDIO FILE\n");
		fflush(stdout);
	}
	
	fileinfo->playbackInfo.duration = getDuration();
	
}

void libMpv::setVid(int id, bool osd) {
    if (id > -1 && fileinfo != nullptr) {
        for(int i=0;i<fileinfo->videos.size();i++){
			if(fileinfo->videos[i].selected)fileinfo->videos[i].selected=false;
			if(fileinfo->videos[i].id == id)fileinfo->videos[i].selected=true;
		}
		std::string idStr = std::to_string(id);
		if(osd){
			const char *cmd[] = {"set", "vid", idStr.c_str(), NULL};
			mpv_command_async(handle, 0, cmd);
		}else{
			const char *cmd[] = {"no-osd", "set", "vid", idStr.c_str(), NULL};
			mpv_command_async(handle, 0, cmd);
		}
    }
}

void libMpv::setAid(int id, bool osd) {
    if (id > -1 && fileinfo != nullptr) {
		for(int i=0;i<fileinfo->audios.size();i++){
			if(fileinfo->audios[i].selected)fileinfo->audios[i].selected=false;
			if(fileinfo->audios[i].id == id)fileinfo->audios[i].selected=true;
		}
		std::string idStr = std::to_string(id);
		if(osd){
			const char *cmd[] = {"set", "aid", idStr.c_str(), NULL};
			mpv_command_async(handle, 0, cmd);
		}else{
			const char *cmd[] = {"no-osd", "set", "aid", idStr.c_str(), NULL};
			mpv_command_async(handle, 0, cmd);
		}
    }
}

void libMpv::setSid(int id, bool osd) {
    if(fileinfo != nullptr){
		for(int i=0;i<fileinfo->subtitles.size();i++){
			if(fileinfo->subtitles[i].selected)fileinfo->subtitles[i].selected=false;
			if(fileinfo->subtitles[i].id == id)fileinfo->subtitles[i].selected=true;
		}
	}
	if(id == -1){
		if(osd){
			const char *cmd[] = {"set", "sid", "no", NULL};
			mpv_command_async(handle, MPV_REPLY_SUB_ADD, cmd);
		}else{
			const char *cmd[] = {"no-osd", "set", "sid", "no", NULL};
			mpv_command_async(handle, MPV_REPLY_SUB_ADD, cmd);
		}
	}else{
		std::string idStr = std::to_string(id);
		if(osd){
			const char *cmd[] = {"set", "sid", idStr.c_str(), NULL};
			mpv_command_async(handle, MPV_REPLY_SUB_ADD, cmd);
		}else{
			const char *cmd[] = {"no-osd", "set", "sid", idStr.c_str(), NULL};
			mpv_command_async(handle, MPV_REPLY_SUB_ADD, cmd);
		}
	}
}

void libMpv::refreshSubtitles() {
	if (!handle || !fileinfo) return;

	fileinfo->subtitles.clear();
	fileInfo::Track dummysubstream{};
	dummysubstream.id = -1;
	dummysubstream.title = "None";
	fileinfo->subtitles.push_back(dummysubstream);

	bool anySelected = false;
	size_t embSubIdx = 0;
	mpv_node node{};
	if (mpv_get_property(handle, "track-list", MPV_FORMAT_NODE, &node) >= 0) {
		if (node.format == MPV_FORMAT_NODE_ARRAY && node.u.list != nullptr) {
			for (int i = 0; i < node.u.list->num; i++) {
				const mpv_node &itemNode = node.u.list->values[i];
				if (itemNode.format != MPV_FORMAT_NODE_MAP || itemNode.u.list == nullptr) continue;

				fileInfo::Track stream{};
				bool isExternal = false;
				std::string externalFilename;

				for (int n = 0; n < itemNode.u.list->num; n++) {
					std::string key = itemNode.u.list->keys[n];
					const mpv_node &val = itemNode.u.list->values[n];
					if (key == "type" && val.format == MPV_FORMAT_STRING && val.u.string) {
						stream.type = val.u.string;
					} else if (key == "id" && val.format == MPV_FORMAT_INT64) {
						stream.id = (int)val.u.int64;
					} else if (key == "demux-id" && val.format == MPV_FORMAT_INT64) {
						stream.demux_id = (int)val.u.int64;
					} else if (key == "title" && val.format == MPV_FORMAT_STRING && val.u.string) {
						stream.title = val.u.string;
					} else if (key == "lang" && val.format == MPV_FORMAT_STRING && val.u.string) {
						stream.language = val.u.string;
					} else if (key == "codec" && val.format == MPV_FORMAT_STRING && val.u.string) {
						stream.codec = val.u.string;
					} else if (key == "selected" && val.format == MPV_FORMAT_FLAG) {
						stream.selected = (val.u.flag != 0);
					} else if (key == "external" && val.format == MPV_FORMAT_FLAG) {
						isExternal = (val.u.flag != 0);
					} else if (key == "external-filename" && val.format == MPV_FORMAT_STRING && val.u.string) {
						externalFilename = val.u.string;
					}
				}

				if (stream.type == "sub") {
					stream.external = isExternal;
					stream.externalPath = externalFilename;
					if (isExternal) {
						if ((stream.title.empty() || stream.title == "Unknown") && !externalFilename.empty()) {
							size_t slash = externalFilename.find_last_of("/\\");
							stream.title = (slash != std::string::npos) ? externalFilename.substr(slash + 1) : externalFilename;
						}
						if (stream.language.empty() || stream.language == "N/A") {
							stream.language = "External";
						}
					} else {
						if (stream.language.empty() || stream.language == "N/A") {
							auto it = fileinfo->bdmvPidLangs.find(stream.demux_id);
							if (it != fileinfo->bdmvPidLangs.end() && !it->second.empty()) {
								stream.language = it->second;
							} else if (embSubIdx < fileinfo->bdmvSubLangs.size() && !fileinfo->bdmvSubLangs[embSubIdx].empty()) {
								stream.language = fileinfo->bdmvSubLangs[embSubIdx];
							}
						}
						embSubIdx++;
						if (stream.title.empty() || stream.title == "Unknown") {
							if (!stream.language.empty() && stream.language != "N/A") {
								std::string friendly = isoLangDisplayName(stream.language);
								stream.title = friendly.empty() ? Utility::toUpper(stream.language) : friendly;
							} else if (!stream.codec.empty()) {
								stream.title = stream.codec;
							}
						}
					}
					if (stream.selected) {
						anySelected = true;
						fileinfo->playbackInfo.sub_id = stream.id;
					}
					fileinfo->subtitles.push_back(stream);
				}
			}
		}
		mpv_free_node_contents(&node);
	}

	if (!anySelected && !fileinfo->subtitles.empty()) {
		fileinfo->subtitles[0].selected = true;
		fileinfo->playbackInfo.sub_id = -1;
	}
}

bool libMpv::addExternalSub(const std::string &_path, const std::string &_title, bool osd) {
	if (!handle || _path.empty()) return false;

	const char *cmd[] = {"sub-add", _path.c_str(), "select", _title.c_str(), NULL};
	int err = mpv_command_async(handle, MPV_REPLY_SUB_ADD, cmd);
	if (err < 0) {
		NXLOG::ERRORLOG("MPV sub-add async failed (%s): %s\n", _path.c_str(), mpv_error_string(err));
		return false;
	}

	if (osd) {
		std::string msg = "Sub: " + _title;
		const char *osdcmd[] = {"show-text", msg.c_str(), "2500", NULL};
		mpv_command_async(handle, 0, osdcmd);
	}
	return true;
}

bool libMpv::addExternalSubAuto(const std::string &_path, const std::string &_title) {
	if (!handle || _path.empty()) return false;

	const char *cmd[] = {"sub-add", _path.c_str(), "auto", _title.c_str(), NULL};
	int err = mpv_command_async(handle, MPV_REPLY_SUB_ADD, cmd);
	if (err < 0) {
		NXLOG::ERRORLOG("MPV sub-add auto async failed (%s): %s\n", _path.c_str(), mpv_error_string(err));
		return false;
	}
	return true;
}

void libMpv::setAspectRatio(double ratio,bool osd){
	mpv_set_property_async(handle, 0,"video-aspect-override", MPV_FORMAT_DOUBLE, &ratio);
}

void libMpv::setBrightness(int value,bool osd){
	if(osd){
		std::string cmd = "set brightness " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set brightness " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}

void libMpv::setContrast(int value,bool osd){
	if(osd){
		std::string cmd = "set contrast " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set contrast " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}

void libMpv::setSaturation(int value,bool osd){
	if(osd){
		std::string cmd = "set saturation " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set saturation " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}

void libMpv::setGamma(int value,bool osd){
	if(osd){
		std::string cmd = "set gamma " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set gamma " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}

void libMpv::setHue(int value,bool osd){
	if(osd){
		std::string cmd = "set hue " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set hue " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}


void libMpv::setRotate(int value,bool osd){
	if(osd){
		if(value == -1){
			std::string cmd = "set video-rotate no";
			mpv_command_string(handle, cmd.c_str());
		}else{
			std::string cmd = "set video-rotate " + std::to_string(value);
			mpv_command_string(handle, cmd.c_str());
		}
	}else{
		if(value == -1){
			std::string cmd = "no-osd set video-rotate no";
			mpv_command_string(handle, cmd.c_str());
		}else{
			std::string cmd = "no-osd set video-rotate " + std::to_string(value);
			mpv_command_string(handle, cmd.c_str());
		}
	}
}


void libMpv::setVolume(int value,bool osd){
	if(osd){
		std::string cmd = "set volume " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set volume " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
	volume = value;
}

int libMpv::getVolume(){
	return volume;
}

bool libMpv::getMute(){
	if(volume == 0)return true;
	return false;
}

void libMpv::toggleMute(){
	if(getMute()){
		setVolume(tmpvolume,false);
	}else{
		tmpvolume = volume;
		setVolume(0,false);
	}
}

void libMpv::setAudioDelay(double value, bool osd){
	mpv_set_property_async(handle, 0,"audio-delay", MPV_FORMAT_DOUBLE, &value);
}


void libMpv::setSubDelay(double value,bool osd){
	mpv_set_property_async(handle, 0,"sub-delay", MPV_FORMAT_DOUBLE, &value);
}

void libMpv::setSubPos(int value,bool osd){
	if(osd){
		std::string cmd = "set sub-pos " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set sub-pos " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}

void libMpv::setSubFontSize(int value,bool osd){
	if(osd){
		std::string cmd = "set sub-font-size " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set sub-font-size " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}
void libMpv::setSubScaleSize(double value,bool osd){
	if(osd){
		std::string cmd = "set sub-scale " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set sub-scale " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}
void libMpv::setSubBorderSize(int value,bool osd){
	if(osd){
		std::string cmd = "set sub-border-size " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set sub-border-size " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}

void libMpv::setSubBorderBlur(double value,bool osd){
	if(osd){
		std::string cmd = "set sub-blur " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set sub-blur " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}

void libMpv::setShadowIntensity(double value,bool osd){
	if(osd){
		std::string cmd = "set sub-shadow-color 0.0/0.0/0.0/" + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set sub-shadow-color 0.0/0.0/0.0/" + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}

void libMpv::setShadowOffset(int value,bool osd){
	if(osd){
		std::string cmd = "set sub-shadow-offset " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}else{
		std::string cmd = "no-osd set sub-shadow-offset " + std::to_string(value);
		mpv_command_string(handle, cmd.c_str());
	}
}
void libMpv::setSubFontColor(std::string hexcolor){
	std::string cmd = "no-osd set sub-color '" + hexcolor + std::string("'");
	mpv_command_string(handle, cmd.c_str());
	
}

void libMpv::setSubBorderColor(std::string hexcolor){
	std::string cmd = "no-osd set sub-border-color '" + hexcolor + std::string("'");
	mpv_command_string(handle, cmd.c_str());
	
}

void libMpv::setAudioEQ(int *eqval,bool osd){
	char eqstring[1024];
	sprintf(eqstring,"no-osd set af equalizer=f=64:width_type=o:w=3.3:g=%d,equalizer=f=400:width_type=o:w=2.0:g=%d,equalizer=f=1250:width_type=o:w=1.3:g=%d,equalizer=f=2830:width_type=o:w=1.0:g=%d,equalizer=f=5600:width_type=o:w=1.0:g=%d,equalizer=f=12500:width_type=o:w=1.3:g=%d",eqval[0],eqval[1],eqval[2],eqval[3],eqval[4],eqval[5]);
	mpv_command_string(handle, eqstring);
	
}


void libMpv::setAudioSuperEQband(float eqval,int band,bool osd){
	
	char eqstring2[512];
	sprintf(eqstring2,"superequalizer=%db=%.1f",band+1,eqval);
	const char *args[] = {"set","af",eqstring2,NULL};
	mpv_command_async(handle,0,args);
	
	
}

void libMpv::setAudioSuperEQ(float *eqval,bool osd){
	
	char eqstring2[1024];
	sprintf(eqstring2,"superequalizer=1b=%.1f:2b=%.1f:3b=%.1f:4b=%.1f:5b=%.1f:6b=%.1f:7b=%.1f:8b=%.1f:9b=%.1f:10b=%.1f:11b=%.1f:12b=%.1f:13b=%.1f:14b=%.1f:15b=%.1f:16b=%.1f:17b=%.1f",eqval[0],eqval[1],eqval[2],eqval[3],eqval[4],eqval[5],eqval[6],eqval[7],eqval[8],eqval[9],eqval[10],eqval[11],eqval[12],eqval[13],eqval[14],eqval[15],eqval[16]);
	const char *args[] = {"set","af",eqstring2,NULL};
	mpv_command_async(handle,0,args);
	
	
}

void libMpv::setDeinterlace(int value){
	if(value == 1){
		mpv_command_string(handle,"vf remove @weavehwdeint");
		mpv_command_string(handle,"vf remove @bobhwdeint");
		mpv_command_string(handle,"vf add @bobhwdeint:lavfi=[deinterlace_nvtegra=mode=bob]");
	}else if(value == 2){
		mpv_command_string(handle,"vf remove @weavehwdeint");
		mpv_command_string(handle,"vf remove @bobhwdeint");
		mpv_command_string(handle,"vf add @weavehwdeint:lavfi=[deinterlace_nvtegra=mode=weave]");
		
	}else{
		mpv_command_string(handle,"vf remove @weavehwdeint");
		mpv_command_string(handle,"vf remove @bobhwdeint");
		
	}
}


void libMpv::setDemuxCache(int mycachesec){
	mpv_set_option_string(handle, "demuxer-readahead-secs", std::to_string(mycachesec).c_str());
}

void libMpv::setLoop(bool val){
	if(val){
		mpv_set_option_string(handle,"loop-file","inf");
	}else{
		mpv_set_option_string(handle,"loop-file","no");
	}
	loop = val;
}

bool libMpv::getLoop(){
	return loop;
}

void libMpv::setAudioNormalize(bool val){
	if(val){
		std::string cmd = "no-osd af add @dynaudnorm:dynaudnorm=g=5:f=250:r=0.9:p=0.5";
		mpv_command_string(handle, cmd.c_str());
		audionorm = val;
		
		
	}else{
		std::string cmd = "no-osd af remove @dynaudnorm";
		mpv_command_string(handle, cmd.c_str());
		audionorm = val;
	}
}

bool libMpv::getAudioNormalize(){
	return audionorm;
}
	
	

void libMpv::setShader(std::string _filename){
	shader_active.store(true);
	const char *cmd[] = {"no-osd", "change-list", "glsl-shaders", "set", _filename.c_str(), NULL};
	mpv_command_async(handle, 0, cmd);
	clockoc = true;					
	SwitchSys::maxClock();
}
void libMpv::clearShader(){
	if (!shader_active.exchange(false)) {
		return;
	}
	const char *cmd[] = {"no-osd", "change-list", "glsl-shaders", "clr", "", NULL};
	mpv_command_async(handle, 0, cmd);
}

void libMpv::resetFileInfo(){
	if(fileinfo!= NULL){
		fileinfo->title = "Unknown";
		fileinfo->path = "";
		fileinfo->resumePath = "";
		fileinfo->resumeSaved = false;
		fileinfo->duration = 0;
		fileinfo->resume = 0;
		fileinfo->bit_rate = 0;
		fileinfo->videos.clear();
		fileinfo->audios.clear();
		fileinfo->subtitles.clear();
		
		fileinfo->chapters.clear();
		
		fileinfo->playbackInfo.vid_id = -1;
		fileinfo->playbackInfo.aud_id = -1;
		fileinfo->playbackInfo.sub_id = -1;
		fileinfo->playbackInfo.position = 0;
		fileinfo->playbackInfo.duration = 0;
		fileinfo->playbackInfo.title = "";
		fileinfo->playbackInfo.artist = "";
		fileinfo->playbackInfo.islive = false;
	}
}


libMpv::~libMpv(){
	if (handle) {
        mpv_terminate_destroy(handle);
    }
}
