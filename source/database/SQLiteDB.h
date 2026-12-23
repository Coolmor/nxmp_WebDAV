#ifndef NXMP_SQLITEDB_H
#define NXMP_SQLITEDB_H

#include <string> 
#include <sqlite3.h>
#include "logger.h"

class SQLiteDB{
public:
	SQLiteDB(std::string _filename);
	~SQLiteDB();
	
	void UpdateDB();
	bool haveResume(std::string path);
	void writeResume(std::string path,int64_t position);
	void deleteResume(std::string path);
	void markCompleted(std::string path);
	void newResume(std::string path,int64_t position);
	void updateResume(std::string path,int64_t position);
	void updateCompleted(std::string path);
	void newCompleted(std::string path);
	
	int64_t getResume(std::string path);
	int getFileDbStatus(std::string path);

	void writeExtSub(const std::string &videoKey, const std::string &subPath, const std::string &subTitle);
	bool getExtSub(const std::string &videoKey, std::string &outSubPath, std::string &outSubTitle);
	void deleteExtSub(const std::string &videoKey);

	// mode: 0 = None, 1 = Embedded (subId), 2 = External (subPath, subTitle)
	void writeSubPref(const std::string &videoKey, int mode, int subId, const std::string &subPath, const std::string &subTitle);
	bool getSubPref(const std::string &videoKey, int &outMode, int &outSubId, std::string &outSubPath, std::string &outSubTitle);
	
	std::string getDbVersion();
	std::string getSQLiteVersion();
	bool getCorrupted();
	bool dbwasUpdated();
	void UpdateDbStats();
	void GetDbStats(int &recnum,int &reccomp);
	
	int loadOrSaveDb(sqlite3 *pInMemory, const char *zFilename, int isSave);
	
private:

	
	bool dbcorrupted = false;
	bool dbUpdated = false;
	int dbmajor;
	int dbminor;
	int dbmicro;
	std::string dbfilename;
	std::string sqliteversion;
	
	int recordCount = 0;
	int completedCount = 0;
	
	sqlite3 *db;
};

#endif