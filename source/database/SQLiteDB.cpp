#include "SQLiteDB.h"
#include <sys/stat.h>


SQLiteDB::SQLiteDB(std::string _filename){
	
	NXLOG::DEBUGLOG("Opening DB\n");
	fflush(stdout);
	dbfilename = _filename;
	sqlite3_stmt *res;
	bool haveversion = false;
	mkdir("/switch", 0777);
	mkdir("/switch/nxmp", 0777);
	int rc = sqlite3_open_v2(_filename.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, "HOS_VFS");
	if (rc != SQLITE_OK || db == nullptr) {
		NXLOG::ERRORLOG("Error Opening DB (%s): %d\n", _filename.c_str(), rc);
		dbcorrupted = true;
		if (db != nullptr) {
			sqlite3_close_v2(db);
			db = nullptr;
		}
		return;
	}
	char *err_msg = 0;
	
	
	
	
	char sqlversion[] = "SELECT sqlite_version();";
	rc = sqlite3_prepare_v2(db, sqlversion, -1, &res, NULL);
	rc = sqlite3_step(res);
	if (rc == SQLITE_ROW) {
		sqliteversion = (char *)sqlite3_column_text(res,0);
	}
	
	sqlite3_finalize(res);
	

	char sql[] = "CREATE TABLE IF NOT EXISTS NXMP(major INTEGER, minor INTEGER, micro INTEGER);";
	rc = sqlite3_exec(db, sql, 0, 0, &err_msg);
	if (rc != SQLITE_OK ) {
		NXLOG::ERRORLOG("Error Creating Table NXMP\n");
	}
	
	char sqlfileresume[] = "CREATE TABLE IF NOT EXISTS FILERESUME(Id INTEGER PRIMARY KEY AUTOINCREMENT , Path TEXT, Position INTEGER,Completed INTEGER default 0);";
	rc = sqlite3_exec(db, sqlfileresume, 0, 0, &err_msg);
	if (rc != SQLITE_OK ) {
		NXLOG::ERRORLOG("Error Creating Table FILERESUME\n");
	}

	char sqlextsub[] = "CREATE TABLE IF NOT EXISTS EXTSUB(Path TEXT PRIMARY KEY, SubPath TEXT, SubTitle TEXT);";
	rc = sqlite3_exec(db, sqlextsub, 0, 0, &err_msg);
	if (rc != SQLITE_OK ) {
		NXLOG::ERRORLOG("Error Creating Table EXTSUB\n");
	}

	char sqlsubpref[] = "CREATE TABLE IF NOT EXISTS SUBPREF(Path TEXT PRIMARY KEY, Mode INTEGER, SubId INTEGER, SubPath TEXT, SubTitle TEXT);";
	rc = sqlite3_exec(db, sqlsubpref, 0, 0, &err_msg);
	if (rc != SQLITE_OK ) {
		NXLOG::ERRORLOG("Error Creating Table SUBPREF\n");
	}
	
	NXLOG::DEBUGLOG("DB JOURNAL MODE\n");
	rc = sqlite3_exec(db, "PRAGMA journal_mode=DELETE;", 0, 0, 0);
	if (rc != SQLITE_OK ) {
		NXLOG::DEBUGLOG("failed to set journal_mode\n");
	}
	
	rc = sqlite3_prepare_v2(db, "SELECT * from NXMP", -1, &res, NULL);
	if (rc != SQLITE_OK) {
	
	}
	
	rc = sqlite3_step(res);
	
	
	if (rc == SQLITE_ROW) {
		dbmajor = sqlite3_column_int(res, 0);
		dbminor = sqlite3_column_int(res, 1);
		dbmicro = sqlite3_column_int(res, 2);
		NXLOG::DEBUGLOG("File DB Version %d.%d.%d\n", dbmajor,dbminor,dbmicro);
		haveversion = true;
    }
	
	sqlite3_finalize(res);
	
	if(!haveversion){
		char sqlquery[64];
		sprintf(sqlquery,"INSERT INTO NXMP VALUES(%d, %d, %d)",VERSION_MAJOR,VERSION_MINOR,VERSION_MICRO);
		rc = sqlite3_exec(db, sqlquery, 0, 0, &err_msg);
		
		if (rc != SQLITE_OK ) {
			dbcorrupted = true;
			NXLOG::ERRORLOG("Error Insert %s\n",err_msg);
			
		}
		if( rc == SQLITE_OK){
			dbmajor = VERSION_MAJOR;
			dbminor = VERSION_MINOR;
			dbmicro = VERSION_MICRO;
		}
	}
	
	if(haveversion){
		
		int checkmajor = VERSION_MAJOR-dbmajor;
		int checkminor = VERSION_MINOR-dbminor;
		int checkmicro = VERSION_MICRO-dbmicro;
		
		if(checkmajor == 0 && checkminor == 0 && checkmicro == 0){
			NXLOG::DEBUGLOG("DB Same Version\n");
		}else{
			NXLOG::DEBUGLOG("DB Version Mismatch\n");
			dbUpdated = true;
			UpdateDB();
		}
		
	}
	
	//this->UpdateDbStats();
	
	
}

SQLiteDB::~SQLiteDB(){
	sqlite3_close_v2(db);
	sqlite3_os_end();
	NXLOG::DEBUGLOG("Deallocator SQLITEDB\n");
}

bool SQLiteDB::dbwasUpdated(){
	return dbUpdated;
}

void SQLiteDB::UpdateDB(){
	char *err_msg = 0;
	int rc = sqlite3_exec(db, "DROP TABLE NXMP", 0, 0, &err_msg);
	if (rc == SQLITE_OK ) {
		NXLOG::DEBUGLOG("Drop NXMP Version Table\n");
	}
	char sql[] = "CREATE TABLE IF NOT EXISTS NXMP(major INTEGER, minor INTEGER, micro INTEGER);";
	rc = sqlite3_exec(db, sql, 0, 0, &err_msg);
	if (rc == SQLITE_OK ) {
		NXLOG::DEBUGLOG("Create TABLE NXMP\n");
	}
	char sqlquery[64];
	sprintf(sqlquery,"INSERT INTO NXMP VALUES(%d, %d, %d)",VERSION_MAJOR,VERSION_MINOR,VERSION_MICRO);
	rc = sqlite3_exec(db, sqlquery, 0, 0, &err_msg);
	if (rc == SQLITE_OK ) {
		NXLOG::DEBUGLOG("Update DB Version\n");
		dbmajor = VERSION_MAJOR;
		dbminor = VERSION_MINOR;
		dbmicro = VERSION_MICRO;
	}
	char sqlquery2[128];
	sprintf(sqlquery2,"ALTER TABLE FILERESUME ADD COLUMN Completed INTEGER default 0");
	rc = sqlite3_exec(db, sqlquery2, 0, 0, &err_msg);
	if (rc == SQLITE_OK ) {
		NXLOG::DEBUGLOG("Added Completed Column\n");
	}
}


bool SQLiteDB::haveResume(std::string path){
	if(!db) return false;
	const char *sqlquery = "SELECT 1 FROM FILERESUME WHERE Path = ? LIMIT 1";
	sqlite3_stmt *res = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &res, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (haveResume): %s\n", sqlite3_errmsg(db));
		return false;
	}
	sqlite3_bind_text(res, 1, path.c_str(), -1, SQLITE_TRANSIENT);
	int rc = sqlite3_step(res);
	sqlite3_finalize(res);
	return (rc == SQLITE_ROW);
}

void SQLiteDB::writeResume(std::string path,int64_t position){
	if(!db) return;
	if(haveResume(path)){
		updateResume(path,position);
	}else{
		newResume(path,position);
	}
}

void SQLiteDB::markCompleted(std::string path){
	if(!db) return;
	if(haveResume(path)){
		updateCompleted(path);
	}else{
		newCompleted(path);
	}
}

void SQLiteDB::updateCompleted(std::string path){
	if(!db) return;
	const char *sqlquery = "UPDATE FILERESUME SET Completed = 1, Position = 0 WHERE Path = ?";
	sqlite3_stmt *stmt = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &stmt, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (updateCompleted): %s\n", sqlite3_errmsg(db));
		return;
	}
	sqlite3_bind_text(stmt, 1, path.c_str(), -1, SQLITE_TRANSIENT);
	if (sqlite3_step(stmt) != SQLITE_DONE) {
		NXLOG::ERRORLOG("DB Error (updateCompleted step): %s\n", sqlite3_errmsg(db));
	}
	sqlite3_finalize(stmt);
}

void SQLiteDB::newCompleted(std::string path){
	if(!db) return;
	const char *sqlquery = "INSERT INTO FILERESUME (Path, Position, Completed) VALUES (?, 0, 1)";
	sqlite3_stmt *stmt = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &stmt, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (newCompleted): %s\n", sqlite3_errmsg(db));
		return;
	}
	sqlite3_bind_text(stmt, 1, path.c_str(), -1, SQLITE_TRANSIENT);
	if (sqlite3_step(stmt) != SQLITE_DONE) {
		NXLOG::ERRORLOG("DB Error (newCompleted step): %s\n", sqlite3_errmsg(db));
	}
	sqlite3_finalize(stmt);
}

void SQLiteDB::newResume(std::string path,int64_t position){
	if(!db) return;
	const char *sqlquery = "INSERT INTO FILERESUME (Path, Position, Completed) VALUES (?, ?, 0)";
	sqlite3_stmt *stmt = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &stmt, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (newResume): %s\n", sqlite3_errmsg(db));
		return;
	}
	sqlite3_bind_text(stmt, 1, path.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_bind_int64(stmt, 2, position);
	if (sqlite3_step(stmt) != SQLITE_DONE) {
		NXLOG::ERRORLOG("DB Error (newResume step): %s\n", sqlite3_errmsg(db));
	}
	sqlite3_finalize(stmt);
}

void SQLiteDB::updateResume(std::string path,int64_t position){
	if(!db) return;
	const char *sqlquery = "UPDATE FILERESUME SET Position = ?, Completed = 0 WHERE Path = ?";
	sqlite3_stmt *stmt = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &stmt, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (updateResume): %s\n", sqlite3_errmsg(db));
		return;
	}
	sqlite3_bind_int64(stmt, 1, position);
	sqlite3_bind_text(stmt, 2, path.c_str(), -1, SQLITE_TRANSIENT);
	if (sqlite3_step(stmt) != SQLITE_DONE) {
		NXLOG::ERRORLOG("DB Error (updateResume step): %s\n", sqlite3_errmsg(db));
	}
	sqlite3_finalize(stmt);
}

int64_t SQLiteDB::getResume(std::string path){
	if(!db) return 0;
	int64_t myret = 0;
	const char *sqlquery = "SELECT Position FROM FILERESUME WHERE Path = ? LIMIT 1";
	sqlite3_stmt *res = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &res, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (getResume): %s\n", sqlite3_errmsg(db));
		return 0;
	}
	sqlite3_bind_text(res, 1, path.c_str(), -1, SQLITE_TRANSIENT);
	if (sqlite3_step(res) == SQLITE_ROW) {
		myret = sqlite3_column_int64(res, 0);
	}
	sqlite3_finalize(res);
	return myret;
}

void SQLiteDB::deleteResume(std::string path){
	if(!db) return;
	const char *sqlquery = "DELETE FROM FILERESUME WHERE Path = ?";
	sqlite3_stmt *stmt = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &stmt, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (deleteResume): %s\n", sqlite3_errmsg(db));
		return;
	}
	sqlite3_bind_text(stmt, 1, path.c_str(), -1, SQLITE_TRANSIENT);
	if (sqlite3_step(stmt) != SQLITE_DONE) {
		NXLOG::ERRORLOG("DB Entry Delete Error: %s\n", sqlite3_errmsg(db));
	}
	sqlite3_finalize(stmt);
}

int SQLiteDB::getFileDbStatus(std::string path){
	if(!db) return 0;
	const char *sqlquery = "SELECT Completed FROM FILERESUME WHERE Path = ? LIMIT 1";
	sqlite3_stmt *res = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &res, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (getFileDbStatus): %s\n", sqlite3_errmsg(db));
		return 0;
	}
	sqlite3_bind_text(res, 1, path.c_str(), -1, SQLITE_TRANSIENT);
	int statusret = 0;
	if (sqlite3_step(res) == SQLITE_ROW) {
		if (sqlite3_column_int(res, 0) == 1) {
			statusret = 2;
		} else {
			statusret = 1;
		}
	}
	sqlite3_finalize(res);
	return statusret;
}

void SQLiteDB::writeExtSub(const std::string &videoKey, const std::string &subPath, const std::string &subTitle){
	if(!db || videoKey.empty() || subPath.empty()) return;
	const char *sqlquery = "INSERT OR REPLACE INTO EXTSUB (Path, SubPath, SubTitle) VALUES (?, ?, ?)";
	sqlite3_stmt *stmt = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &stmt, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (writeExtSub): %s\n", sqlite3_errmsg(db));
		return;
	}
	sqlite3_bind_text(stmt, 1, videoKey.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(stmt, 2, subPath.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(stmt, 3, subTitle.c_str(), -1, SQLITE_TRANSIENT);
	if (sqlite3_step(stmt) != SQLITE_DONE) {
		NXLOG::ERRORLOG("DB Error (writeExtSub step): %s\n", sqlite3_errmsg(db));
	}
	sqlite3_finalize(stmt);
}

bool SQLiteDB::getExtSub(const std::string &videoKey, std::string &outSubPath, std::string &outSubTitle){
	outSubPath.clear();
	outSubTitle.clear();
	if(!db || videoKey.empty()) return false;
	const char *sqlquery = "SELECT SubPath, SubTitle FROM EXTSUB WHERE Path = ? LIMIT 1";
	sqlite3_stmt *res = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &res, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (getExtSub): %s\n", sqlite3_errmsg(db));
		return false;
	}
	sqlite3_bind_text(res, 1, videoKey.c_str(), -1, SQLITE_TRANSIENT);
	bool found = false;
	if (sqlite3_step(res) == SQLITE_ROW) {
		const unsigned char *p = sqlite3_column_text(res, 0);
		const unsigned char *t = sqlite3_column_text(res, 1);
		if (p) outSubPath = reinterpret_cast<const char *>(p);
		if (t) outSubTitle = reinterpret_cast<const char *>(t);
		found = !outSubPath.empty();
	}
	sqlite3_finalize(res);
	return found;
}

void SQLiteDB::deleteExtSub(const std::string &videoKey){
	if(!db || videoKey.empty()) return;
	const char *sqlquery = "DELETE FROM EXTSUB WHERE Path = ?";
	sqlite3_stmt *stmt = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &stmt, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (deleteExtSub): %s\n", sqlite3_errmsg(db));
		return;
	}
	sqlite3_bind_text(stmt, 1, videoKey.c_str(), -1, SQLITE_TRANSIENT);
	if (sqlite3_step(stmt) != SQLITE_DONE) {
		NXLOG::ERRORLOG("DB Error (deleteExtSub step): %s\n", sqlite3_errmsg(db));
	}
	sqlite3_finalize(stmt);
}

void SQLiteDB::writeSubPref(const std::string &videoKey, int mode, int subId, const std::string &subPath, const std::string &subTitle){
	if(!db || videoKey.empty()) return;
	const char *sqlquery = "INSERT OR REPLACE INTO SUBPREF (Path, Mode, SubId, SubPath, SubTitle) VALUES (?, ?, ?, ?, ?)";
	sqlite3_stmt *stmt = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &stmt, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (writeSubPref): %s\n", sqlite3_errmsg(db));
		return;
	}
	sqlite3_bind_text(stmt, 1, videoKey.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_bind_int(stmt, 2, mode);
	sqlite3_bind_int(stmt, 3, subId);
	sqlite3_bind_text(stmt, 4, subPath.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(stmt, 5, subTitle.c_str(), -1, SQLITE_TRANSIENT);
	if (sqlite3_step(stmt) != SQLITE_DONE) {
		NXLOG::ERRORLOG("DB Error (writeSubPref step): %s\n", sqlite3_errmsg(db));
	}
	sqlite3_finalize(stmt);
}

bool SQLiteDB::getSubPref(const std::string &videoKey, int &outMode, int &outSubId, std::string &outSubPath, std::string &outSubTitle){
	outMode = -1;
	outSubId = -1;
	outSubPath.clear();
	outSubTitle.clear();
	if(!db || videoKey.empty()) return false;
	const char *sqlquery = "SELECT Mode, SubId, SubPath, SubTitle FROM SUBPREF WHERE Path = ? LIMIT 1";
	sqlite3_stmt *res = nullptr;
	if (sqlite3_prepare_v2(db, sqlquery, -1, &res, NULL) != SQLITE_OK) {
		NXLOG::ERRORLOG("DB Error (getSubPref): %s\n", sqlite3_errmsg(db));
		return false;
	}
	sqlite3_bind_text(res, 1, videoKey.c_str(), -1, SQLITE_TRANSIENT);
	bool found = false;
	if (sqlite3_step(res) == SQLITE_ROW) {
		outMode = sqlite3_column_int(res, 0);
		outSubId = sqlite3_column_int(res, 1);
		const unsigned char *p = sqlite3_column_text(res, 2);
		const unsigned char *t = sqlite3_column_text(res, 3);
		if (p) outSubPath = reinterpret_cast<const char *>(p);
		if (t) outSubTitle = reinterpret_cast<const char *>(t);
		found = true;
	}
	sqlite3_finalize(res);
	if (found) return true;

	// Backwards compatibility with EXTSUB table from earlier releases
	if (getExtSub(videoKey, outSubPath, outSubTitle)) {
		outMode = 2;
		outSubId = -1;
		return true;
	}
	return false;
}

std::string SQLiteDB::getDbVersion(){
	
	char outver[32];
	sprintf(outver,"v%d.%d.%d", dbmajor,dbminor,dbmicro);
		
	return outver;
}

void SQLiteDB::GetDbStats(int &recnum,int &reccomp){
	recnum = recordCount;
	reccomp = completedCount;
}

static int rowcount_callback(void *count, int argc, char **argv, char **azColName) {
    int *c = (int *)count;
    *c = atoi(argv[0]);
    return 0;
}

void SQLiteDB::UpdateDbStats(){
	NXLOG::DEBUGLOG("Updating Db Stats\n");
	int rc = sqlite3_exec(db, "select count(*) from FILERESUME", rowcount_callback, &recordCount, NULL);
    if (rc != SQLITE_OK) {
		NXLOG::DEBUGLOG("ERROR ON COUNT RECORD\n");
        recordCount = 0;
    }
	rc = sqlite3_exec(db, "select count(*) from FILERESUME WHERE Completed==1", rowcount_callback, &completedCount, NULL);
    if (rc != SQLITE_OK) {
		NXLOG::DEBUGLOG("ERROR ON COMPLETED RECORD\n");
        completedCount = 0;
    }
}

std::string SQLiteDB::getSQLiteVersion(){
	return sqliteversion;
}

bool SQLiteDB::getCorrupted(){
	return dbcorrupted;
}
