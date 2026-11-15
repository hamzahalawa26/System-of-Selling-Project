#pragma once
#include <string>
namespace Maintenance {
// Requires an authorized Admin caller. Always backs up before any deletion.
// Preserves users, settings, passwords, discount codes and image files.
bool freshStart(bool admin,std::wstring &backupPath,std::string &error);
}
