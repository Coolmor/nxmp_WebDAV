#ifndef NXMP_NETWORKSHARECLASS_H
#define NXMP_NETWORKSHARECLASS_H

#include <string>
#include <vector>
#include "iniparser.h"


class CNetworkShare{
public:
	CNetworkShare();
	~CNetworkShare();
	
	oldnetworkSource GenConfigLine();
	
	bool isValidShare();
	
	char const *protonames[7] = {"HTTP","FTP","SSH","SMB","NFS","WEBDAV","WEBDAVS"};
	int protodefports[7] = {80,21,22,0,0,80,443};

	std::string name = "";
	unsigned int type;
	
	std::string httpstring = "";
	
	bool anon;
	std::string address = "";
	unsigned int port;
	std::string username= "";
	std::string password = "";
	std::string remoteshare = "";
	
	
};



#endif