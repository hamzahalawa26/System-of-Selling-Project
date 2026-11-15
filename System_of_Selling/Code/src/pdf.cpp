#include "pdf.h"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace Pdf {
namespace {
// ISO 32000 RunLengthDecode: literal packets, repeated bytes, then EOD=128.
std::string encode(const std::vector<std::uint8_t> &bytes){
 std::string result;
 std::size_t i=0;
 while(i<bytes.size()){
  std::size_t run=1;
  while(i+run<bytes.size()&&run<128&&bytes[i+run]==bytes[i])++run;
  if(run>=3){result.push_back(static_cast<char>(257-run));result.push_back(static_cast<char>(bytes[i]));i+=run;continue;}
  const std::size_t start=i;i+=run;
  while(i<bytes.size()&&i-start<128){
   run=1;while(i+run<bytes.size()&&run<3&&bytes[i+run]==bytes[i])++run;
   if(run>=3)break;
   // A literal packet must never exceed 128 bytes.
   i+=std::min(run,128-(i-start));
  }
  result.push_back(static_cast<char>(i-start-1));
  result.append(reinterpret_cast<const char*>(bytes.data()+start),i-start);
 }
 result.push_back(static_cast<char>(128));return result;
}
}
bool Document::addBgra(const std::uint8_t *pixels,int width,int height){
 if(!pixels||width<=0||height<=0||width>10000||height>10000)return false;
 const std::size_t count=static_cast<std::size_t>(width)*height;
 std::vector<std::uint8_t> gray(count);
 for(std::size_t i=0;i<count;++i){const auto *p=pixels+4*i;gray[i]=static_cast<std::uint8_t>((29u*p[0]+150u*p[1]+77u*p[2]+128u)>>8);}
 pages.push_back({width,height,encode(gray)});return true;
}
bool Document::write(std::ostream &out) const {
 if(pages.empty()||pages.size()>100000)return false;
 out<<"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n";
 std::vector<std::streamoff> offsets(3+3*pages.size());
 auto object=[&](std::size_t id){offsets[id]=static_cast<std::streamoff>(out.tellp());out<<id<<" 0 obj\n";};
 object(1);out<<"<< /Type /Catalog /Pages 2 0 R >>\nendobj\n";
 object(2);out<<"<< /Type /Pages /Count "<<pages.size()<<" /Kids [";
 for(std::size_t i=0;i<pages.size();++i)out<<3+3*i<<" 0 R ";
 out<<"] >>\nendobj\n";
 for(std::size_t i=0;i<pages.size();++i){
  const auto &page=pages[i];const auto id=3+3*i;
  object(id);out<<"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595.28 841.89] /Resources << /XObject << /Receipt "<<id+2<<" 0 R >> >> /Contents "<<id+1<<" 0 R >>\nendobj\n";
  const std::string drawing="q\n595.28 0 0 841.89 0 0 cm\n/Receipt Do\nQ\n";
  object(id+1);out<<"<< /Length "<<drawing.size()<<" >>\nstream\n"<<drawing<<"endstream\nendobj\n";
  object(id+2);out<<"<< /Type /XObject /Subtype /Image /Width "<<page.width<<" /Height "<<page.height<<" /ColorSpace /DeviceGray /BitsPerComponent 8 /Filter /RunLengthDecode /Length "<<page.pixels.size()<<" >>\nstream\n";
  out.write(page.pixels.data(),static_cast<std::streamsize>(page.pixels.size()));out<<"\nendstream\nendobj\n";
 }
 const auto xref=out.tellp();out<<"xref\n0 "<<offsets.size()<<"\n0000000000 65535 f \n";
 for(std::size_t i=1;i<offsets.size();++i){if(offsets[i]<0||offsets[i]>9999999999LL)return false;out<<std::setw(10)<<std::setfill('0')<<offsets[i]<<" 00000 n \n";}
 out<<"trailer\n<< /Size "<<offsets.size()<<" /Root 1 0 R >>\nstartxref\n"<<xref<<"\n%%EOF\n";return static_cast<bool>(out);
}
bool Document::save(const std::filesystem::path &path,std::string &error) const {
 error.clear();std::filesystem::path temporary;
 try{
  if(pages.empty())throw std::runtime_error("No receipt pages were generated.");
  const auto target=std::filesystem::absolute(path);
  // Reserve a sibling file, finish and close it, then replace the destination.
  // An error never truncates the customer's existing invoice.
#ifdef _WIN32
  wchar_t name[MAX_PATH]{};
  if(!GetTempFileNameW(target.parent_path().c_str(),L"sos",0,name))throw std::system_error(static_cast<int>(GetLastError()),std::system_category());
  temporary=name;
#else
  std::string pattern=(target.parent_path()/".receipt-XXXXXX").string();
  std::vector<char> name(pattern.begin(),pattern.end());name.push_back('\0');
  const int fd=mkstemp(name.data());if(fd<0)throw std::system_error(errno,std::generic_category());
  close(fd);temporary=name.data();
#endif
  std::ofstream output(temporary,std::ios::binary|std::ios::trunc);
  if(!output||!write(output))throw std::runtime_error("Unable to write the PDF file. Check free disk space and folder permissions.");
  output.flush();if(!output)throw std::runtime_error("Unable to finish writing the PDF file.");
  output.close();if(!output)throw std::runtime_error("Unable to close the PDF file.");
#ifdef _WIN32
  if(!MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::system_error(static_cast<int>(GetLastError()),std::system_category());
#else
  std::filesystem::rename(temporary,target);
#endif
  temporary.clear();return true;
 }catch(const std::exception &exception){error=exception.what();if(!temporary.empty()){std::error_code ignored;std::filesystem::remove(temporary,ignored);}return false;}
}
}
