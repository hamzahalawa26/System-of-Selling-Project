#pragma once
#include <string>
#include <vector>
#include <map>

using Row = std::map<std::string, std::string>;
using Rows = std::vector<Row>;

// Lightweight dynamic bridge to the SQLite engine bundled with Windows 10/11.
// No Qt runtime, SQLite installation, SDK .lib or third-party package is needed.
namespace DB {
 bool open(std::wstring &error);
 void close();
 bool execute(const std::string &sql);
 Rows query(const std::string &sql);
 std::string quote(const std::string &value);
 std::string setting(const std::string &key, const std::string &fallback = "");
 bool setSetting(const std::string &key, const std::string &value);
 long long lastId();
 int changes();
 std::wstring path();
 std::string error();
 std::wstring backupDirectory();
 bool backup(const std::wstring &destination,std::wstring &error);
 bool exportSalesCsv(const std::wstring &destination,std::wstring &error);
 bool restore(const std::wstring &source,std::wstring &safetyBackup,std::wstring &error);
}
std::string utf8(const std::wstring &value);
std::wstring wide(const std::string &value);
std::string value(const Row &row, const char *key);
double number(const Row &row, const char *key);
