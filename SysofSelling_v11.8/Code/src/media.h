#pragma once
#include <string>
namespace Media {
bool validate(const std::wstring &path,std::wstring &error);
bool importImage(const std::wstring &source,const std::wstring &directory,std::wstring &stored,bool &created,std::wstring &error);
}
