#include <windows.h>
#include <objidl.h>
#include <objbase.h>
#include <gdiplus.h>
#include <filesystem>
#include <vector>
#include <algorithm>
#include "media.h"
namespace Media {
bool validate(const std::wstring &path,std::wstring &error){
 Gdiplus::Image image(path.c_str());
 if(image.GetLastStatus()!=Gdiplus::Ok||image.GetWidth()==0||image.GetHeight()==0){error=L"تعذر فتح الصورة. اختر PNG أو JPG أو BMP أو GIF أو TIFF، وتأكد من تنزيل الملف محلياً.";return false;}
 if(image.GetWidth()>16000||image.GetHeight()>16000||static_cast<unsigned long long>(image.GetWidth())*image.GetHeight()>50000000ULL){error=L"الصورة كبيرة جداً. اختر صورة أصغر من 50 ميغابكسل.";return false;}
 return true;
}
bool importImage(const std::wstring &source,const std::wstring &directory,std::wstring &stored,bool &created,std::wstring &error){
 created=false;if(!validate(source,error))return false;
 try{
  const std::filesystem::path folder(std::filesystem::absolute(directory)),input(std::filesystem::absolute(source));std::filesystem::create_directories(folder);
  if(std::filesystem::equivalent(input.parent_path(),folder)){stored=std::filesystem::absolute(input).wstring();return true;}
  UINT count=0,bytes=0;if(Gdiplus::GetImageEncodersSize(&count,&bytes)!=Gdiplus::Ok||bytes==0){error=L"تعذر تشغيل حفظ الصور في Windows.";return false;}
  std::vector<unsigned char> buffer(bytes);auto *codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(buffer.data());
  if(Gdiplus::GetImageEncoders(count,bytes,codecs)!=Gdiplus::Ok){error=L"تعذر قراءة صيغ الصور.";return false;}
  CLSID png{};bool found=false;for(UINT i=0;i<count;++i)if(std::wstring(codecs[i].MimeType)==L"image/png"){png=codecs[i].Clsid;found=true;break;}
  if(!found){error=L"ترميز PNG غير متوفر.";return false;}
  GUID guid{};if(FAILED(CoCreateGuid(&guid))){error=L"تعذر إنشاء اسم للصورة.";return false;}wchar_t id[40]{};StringFromGUID2(guid,id,40);
  auto target=folder/(std::wstring(id)+L".png");Gdiplus::Image image(source.c_str());
  const double scale=std::min(1.0,1024.0/std::max(image.GetWidth(),image.GetHeight()));
  const int width=std::max(1,(int)(image.GetWidth()*scale)),height=std::max(1,(int)(image.GetHeight()*scale));
  Gdiplus::Bitmap normalized(width,height,PixelFormat32bppARGB);
  {
   Gdiplus::Graphics graphics(&normalized);graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);graphics.Clear(Gdiplus::Color(0,255,255,255));
   if(graphics.DrawImage(&image,0,0,width,height)!=Gdiplus::Ok){error=L"تعذر تجهيز الصورة. اختر ملف صورة آخر.";return false;}
  }
  if(normalized.Save(target.c_str(),&png,nullptr)!=Gdiplus::Ok){std::error_code ec;std::filesystem::remove(target,ec);error=L"تعذر حفظ نسخة الصورة. تحقق من صلاحية الكتابة.";return false;}
  stored=target.wstring();created=true;return true;
 }catch(...){error=L"تعذر الوصول إلى ملف الصورة أو مجلد حفظ الصور.";return false;}
}
}
