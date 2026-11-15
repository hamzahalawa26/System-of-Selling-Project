#include "barcode.h"
namespace Barcode {
std::string normalize(const std::string &scan){
 const auto first=scan.find_first_not_of(" \t\r\n"),last=scan.find_last_not_of(" \t\r\n");
 if(first==std::string::npos)return {};
 std::string input=scan.substr(first,last-first+1),out;
 for(size_t i=0;i<input.size();++i){
  const unsigned char a=(unsigned char)input[i];
  if(i+1<input.size()){
   const unsigned char b=(unsigned char)input[i+1];
   if((a==0xd9&&b>=0xa0&&b<=0xa9)||(a==0xdb&&b>=0xb0&&b<=0xb9)){
    out+=(char)('0'+(b-(a==0xd9?0xa0:0xb0)));++i;continue;
   }
  }
  out+=input[i];
 }
 return out;
}
}
