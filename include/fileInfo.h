#ifndef NXMP_FILEINFO_H
#define NXMP_FILEINFO_H

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class fileInfo {

public:

    class Track {
    public:
        int id;
        int demux_id = -1;
        std::string type;
        std::string title = "Unknown";
        std::string language = "N/A";
        std::string codec;
        int channels;
        int bit_rate;
        int sample_rate;
        int width;
        int height;
		bool albumart = false;
		bool selected = false;
		bool external = false;
		std::string externalPath;
    };
	
	class Chapter{
	public:
		std::string title;
		double time;
	};

    class Playback {
    public:
        int vid_id = -1;
        int aud_id = -1;
        int sub_id = -1;
        int position = 0;
		int duration = 0;
		std::string title;
		std::string artist;
		double getplayPerc(){
			return (double)position/(double)duration;
		}
		double getplayPercCache(int64_t cachesec){
			return (double)(position+(double)cachesec)/(double)duration;
		}
		bool islive = false;
    };

    
    std::string title = "Unknown";
    std::string path;
    std::string resumePath;
    const std::string &getResumePath() const { return resumePath.empty() ? path : resumePath; }
    std::vector<std::pair<std::string, std::string>> autoExtSubs;
    std::unordered_map<int, std::string> bdmvPidLangs;
    std::vector<std::string> bdmvAudioLangs;
    std::vector<std::string> bdmvSubLangs;
    bool resumeSaved = false;
    long duration = 0;
	long resume = 0;
    int bit_rate = 0;
    std::vector<Track> videos;
    std::vector<Track> audios;
    std::vector<Track> subtitles;
	
	std::vector<Chapter> chapters;
	
	Playback playbackInfo;
    

};

#endif