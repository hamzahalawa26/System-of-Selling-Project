#include <windows.h>
#include <objidl.h> // GDI+ needs COM/RPC types when WIN32_LEAN_AND_MEAN is set.
#include <commctrl.h>
#include <commdlg.h>
#include <winspool.h>
#include <shlobj.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <cmath>
#include "db.h"
#include "reports.h"
#include "media.h"
#include "auth.h"
#include "barcode.h"
#include "ui.h"
#include "pdf.h"
#include "coupons.h"
#include "maintenance.h"
#include "forecast.h"
#include <filesystem>
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")

namespace {
const wchar_t *APP=L"SystemOfSellingApp",*FORM=L"SystemOfSellingForm",*GALLERY=L"SystemOfSellingGallery";
const char *ACCOUNT_KEYS[]={"Admin1","User1","User2","User3"};
constexpr int ACCOUNT_COUNT=sizeof(ACCOUNT_KEYS)/sizeof(ACCOUNT_KEYS[0]);
constexpr UINT ADD_PRODUCT_MESSAGE=WM_APP+1;
constexpr UINT FILTER_PRODUCTS_MESSAGE=WM_APP+2;
constexpr UINT SCAN_BARCODE_MESSAGE=WM_APP+3;
HINSTANCE instance=nullptr; HWND mainWindow=nullptr,table=nullptr,cartTable=nullptr,barcodeBox=nullptr,totalLabel=nullptr,galleryWindow=nullptr,checkoutButton=nullptr,removeButton=nullptr,increaseButton=nullptr,decreaseButton=nullptr,searchBox=nullptr,categoryBox=nullptr,categoryList=nullptr; WNDPROC barcodeEditOriginal=nullptr; HIMAGELIST cartRowImages=nullptr,adminProductImages=nullptr; ULONG_PTR gdiplusToken=0;
HFONT font=nullptr, titleFont=nullptr, buttonFont=nullptr; HBRUSH backgroundBrush=nullptr; int page=0,galleryScroll=0; std::string userKey,userName,userRole;bool sessionActive=false,cartReview=false,forecastDemo=false;long long currentShift=0;
std::string selectedCategory,productFilter;std::vector<std::wstring> categoryNames;Reports::Stats dashboardStats,previousStats;Rows chartDays;Row dashboardBestSeller;int dashboardOpenShifts=0;
std::vector<std::string> cartImageKeys;std::vector<int> cartImageIndices;
std::vector<HBITMAP> productBitmaps;std::vector<HWND> productButtons;
bool isAdmin(){return sessionActive&&userRole=="admin";}
// Hidden features. Their code and stored data are kept; set to true to show them again.
constexpr bool SHOW_SHIFTS=false,SHOW_COUPONS=false,SHOW_CART_REVIEW=false;
// Products that are still in stock and expire within two months (or already expired).
const char *EXPIRING_WHERE="expiry_date<>'' AND expiry_date<=date('now','localtime','+2 months') AND (stock_limited=0 OR stock>0)";
std::vector<Row> current; std::vector<Row> cart;
Coupons::Coupon appliedCoupon;
enum{NAV_SALE=100,NAV_PRODUCTS,NAV_INVOICES,NAV_DEBTS,NAV_SETTINGS,NAV_DASHBOARD,NAV_SHIFTS,NAV_WAREHOUSE,NAV_COUPONS,NAV_FORECAST,ACT_ADD=200,ACT_EDIT,ACT_DELETE,ACT_PAY,ACT_SEARCH,ACT_ADD_CART,ACT_REMOVE_CART,ACT_CHECKOUT,ACT_REFRESH,ACT_PRINT,ACT_SWITCH_USER,ACT_INCREASE,ACT_DECREASE,ACT_PICK_USER=300,ACT_BROWSE_IMAGE=650,ACT_SHIFT_DETAILS,ACT_LOGIN,ACT_CATEGORIES,ACT_CATEGORY_LIST,ACT_LOGOUT_PASSWORD,ACT_PAPER,ACT_PDF,ACT_LANG_AR,ACT_LANG_EN,ACT_LANG_BACK,ACT_LANGUAGE,ACT_VIEW_CART,ACT_BACK_PRODUCTS,ACT_SET_QUANTITY,ACT_START_SHIFT,ACT_SHIFT_PASSWORD,ACT_INVOICE_PASSWORD,ACT_STOCK_THRESHOLD,ACT_BACKUP,ACT_EXIT_APP,ACT_COUPON,ACT_CLEAR_COUPON,ACT_COUPON_TOGGLE,ACT_FRESH_START,ACT_DEMO_FORECAST,ACT_RESTORE,ACT_PICK_PRODUCT=1200};
std::wstring W(const Row&r,const char *k){return wide(value(r,k));}
std::wstring paymentName(const Row &r){const std::string m=value(r,"pay_method");if(m=="cash")return Ui::choose(L"نقداً",L"Cash");if(m=="card")return Ui::choose(L"بطاقة",L"Card");if(m=="transfer")return Ui::choose(L"تحويل",L"Transfer");if(m=="credit")return Ui::choose(L"ذمم",L"Credit");if(m=="installment")return Ui::choose(L"دفعات",L"Installments");return wide(m);}
std::wstring money(double v){std::wostringstream ss;ss<<std::fixed<<std::setprecision(3)<<v;return ss.str();}
std::string txt(HWND h){int n=GetWindowTextLengthW(h);std::wstring s(n+1,L'\0');GetWindowTextW(h,s.data(),n+1);s.resize(n);return utf8(s);}
double real(const std::string &s){try{return std::stod(s);}catch(...){return 0;}}
int integer(const std::string &s){try{return std::stoi(s);}catch(...){return 0;}}
std::string sqlNum(double x){std::ostringstream s;s<<std::fixed<<std::setprecision(3)<<x;return s.str();}
std::wstring storeTitle(){const auto name=DB::setting("store_name");return name.find_first_not_of(" \t\r\n")==std::string::npos?L"System of Selling":wide(name);}
void updateWindowTitle(){if(mainWindow)SetWindowTextW(mainWindow,(storeTitle()+L" | "+(sessionActive?wide(userName):std::wstring(Ui::choose(L"تسجيل الدخول",L"Sign in")))).c_str());}
void alert(const std::wstring &s,UINT flags=MB_OK|MB_ICONINFORMATION){MessageBoxW(mainWindow,s.c_str(),storeTitle().c_str(),flags);}
void dbError(){alert(Ui::choose(L"خطأ في قاعدة البيانات: ",L"Database error: ")+wide(DB::error()),MB_OK|MB_ICONERROR);}
HWND control(HWND parent,const wchar_t *type,const std::wstring &label,DWORD style,int x,int y,int w,int h,int id=0,DWORD ex=0){if(Ui::english&&std::wstring(type)==L"STATIC"&&(style&SS_TYPEMASK)==SS_RIGHT)style=(style&~SS_TYPEMASK)|SS_LEFT;HWND c=CreateWindowExW(ex,type,label.c_str(),WS_CHILD|WS_VISIBLE|style,x,y,w,h,parent,(HMENU)(INT_PTR)id,instance,nullptr);if(c)SendMessageW(c,WM_SETFONT,(WPARAM)font,TRUE);return c;}
HWND button(HWND p,const wchar_t *label,int x,int y,int w,int id){return control(p,L"BUTTON",label,BS_OWNERDRAW|WS_TABSTOP,x,y,w,40,id);}
std::string now(){std::time_t t=std::time(nullptr);std::tm lt{};localtime_s(&lt,&t);char b[40];std::strftime(b,sizeof b,"%Y-%m-%dT%H:%M:%S",&lt);return b;}
std::string nextInvoice(const std::string &prefix){auto r=DB::query("SELECT COALESCE(MAX(id),0)+1 AS seq FROM invoices");return prefix+"-"+std::to_string(r.empty()?1:integer(value(r[0],"seq")));}

struct Field {std::wstring label;std::string initial;bool password=false,checkbox=false,date=false;};
struct FormData {std::wstring title;std::vector<Field> fields;std::vector<HWND> inputs;bool accepted=false,userPicker=false,checkout=false,outputPicker=false,languagePicker=false,pendingEnglish=false;std::string pendingAccount;int outputChoice=0;HWND hwnd=nullptr,paymentPreview=nullptr,cashButton=nullptr,cardButton=nullptr;double paymentTotal=-1;int paymentField=-1,discountField=-1,imageField=-1,methodSelection=0;HWND imagePreview=nullptr;HBITMAP previewBitmap=nullptr;WNDPROC productBarcodeOriginal=nullptr;};
void drawButton(const DRAWITEMSTRUCT *d);
void addBarcode();
void printInvoice(const Row &invoice);
void refresh();
void notifyExpiry();
void updateCart();
void layoutSale();
void layoutCartReview();
void createCartReview();
void addGalleryProduct(int id);
HBITMAP galleryBitmap(const std::string &path,int side=180);
void filterProducts();
void login();
bool logout(bool exiting);
void drawDashboard(HDC dc,const RECT &client);
void layoutDashboardTable();
bool configureLogoutPassword();
bool configureShiftPassword();
bool configureInvoicePassword();
void startShift();
void autoBackup();
void saveBackup();
void restoreBackup();
void applyCoupon();
void editCoupon(bool editing);
void toggleCoupon();
void deleteCoupon();
void freshStart();
double cartSubtotal(){double result=0;for(const auto &row:cart)result+=number(row,"price")*number(row,"qty");return std::round(result*1000.0)/1000.0;}
void setProductPreview(FormData *f,const std::wstring &path){
 HBITMAP next=galleryBitmap(utf8(path));SendMessageW(f->imagePreview,STM_SETIMAGE,IMAGE_BITMAP,(LPARAM)next);
 if(f->previewBitmap)DeleteObject(f->previewBitmap);f->previewBitmap=next;
}
bool readAccountForLogin(const std::string &key,Row &account){
 bool known=false;for(const char *allowed:ACCOUNT_KEYS)if(key==allowed){known=true;break;}
 if(!known){alert(Ui::choose(L"هذا الحساب غير موجود ضمن حسابات النظام.",L"This account is not a system account."),MB_OK|MB_ICONERROR);return false;}
 const auto rows=DB::query("SELECT display_name,role FROM users WHERE key="+DB::quote(key)+" LIMIT 1");
 if(!DB::error().empty()){dbError();return false;}
 if(rows.empty()){alert(Ui::choose(L"تعذر العثور على الحساب",L"Account not found"),MB_OK|MB_ICONERROR);return false;}
 const std::string expected=key.rfind("Admin",0)==0?"admin":"user";
 if(value(rows.front(),"role")!=expected){alert(Ui::choose(L"دور الحساب لا يطابق نوعه. لم يتم تسجيل الدخول؛ راجع إعدادات الحساب دون تغيير البيانات تلقائياً.",L"The account role does not match its type. Sign-in was cancelled. Review the account data."),MB_OK|MB_ICONERROR);return false;}
 if(expected=="user"&&!Auth::configured()){alert(Ui::choose(L"يجب على Admin تعيين كلمة مرور الدخول أولاً.",L"Admin must set the sign-in password first."),MB_OK|MB_ICONWARNING);return false;}
 account=rows.front();return true;
}
bool activateAccount(const std::string &key,bool english){
 Row account;if(!readAccountForLogin(key,account))return false;
 userKey=key;userName=value(account,"display_name");userRole=value(account,"role");
 Ui::english=userRole=="user"&&english;currentShift=0;sessionActive=true;return true;
}
bool beginAccount(FormData *f,const std::string &key,bool english){
 if(!f||!f->userPicker)return false;
 Row account;if(!readAccountForLogin(key,account))return false;
 // Stage the choice. Global session state is committed by form() after closing.
 f->pendingAccount=key;f->pendingEnglish=value(account,"role")=="user"&&english;
 f->accepted=true;DestroyWindow(f->hwnd);return true;
}
void showLanguageChoices(FormData *f){
 for(HWND c=GetWindow(f->hwnd,GW_CHILD);c;){HWND next=GetWindow(c,GW_HWNDNEXT);DestroyWindow(c);c=next;}
 f->languagePicker=true;SetWindowTextW(f->hwnd,L"اختيار اللغة / Choose language");
 control(f->hwnd,L"STATIC",L"اختر لغة شاشة البيع / Choose your language",SS_CENTER,24,24,512,44);
 control(f->hwnd,L"BUTTON",L"العربية",BS_OWNERDRAW|WS_TABSTOP,288,94,248,100,ACT_LANG_AR);
 control(f->hwnd,L"BUTTON",L"English",BS_OWNERDRAW|WS_TABSTOP,24,94,248,100,ACT_LANG_EN);
 control(f->hwnd,L"BUTTON",L"رجوع / Back",BS_OWNERDRAW|WS_TABSTOP,24,238,512,56,ACT_LANG_BACK);
 SetFocus(GetDlgItem(f->hwnd,ACT_LANG_AR));
}
LRESULT CALLBACK productBarcodeProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
 auto *f=(FormData*)GetWindowLongPtrW(h,GWLP_USERDATA);
 if(f&&msg==WM_GETDLGCODE&&wp==VK_RETURN)return DLGC_WANTALLKEYS;
 if(f&&msg==WM_KEYDOWN&&wp==VK_RETURN){HWND next=GetNextDlgTabItem(GetParent(h),h,FALSE);if(next)SetFocus(next);return 0;}
 if(msg==WM_CHAR&&wp==L'\r')return 0;
 return f&&f->productBarcodeOriginal?CallWindowProcW(f->productBarcodeOriginal,h,msg,wp,lp):DefWindowProcW(h,msg,wp,lp);
}
LRESULT CALLBACK barcodeEditProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
 if(msg==WM_GETDLGCODE&&wp==VK_RETURN)return DLGC_WANTALLKEYS;
 if(msg==WM_KEYDOWN&&wp==VK_RETURN){PostMessageW(mainWindow,SCAN_BARCODE_MESSAGE,0,0);return 0;}
 if(msg==WM_CHAR&&wp==L'\r')return 0;
 return barcodeEditOriginal?CallWindowProcW(barcodeEditOriginal,h,msg,wp,lp):DefWindowProcW(h,msg,wp,lp);
}
void updatePaymentPreview(FormData *f){
 if(!f||!f->paymentPreview||f->paymentField<0||(size_t)f->paymentField>=f->inputs.size())return;
 const double discount=f->discountField>=0&&(size_t)f->discountField<f->inputs.size()?real(txt(f->inputs[f->discountField])):0.0;
 const double amount=std::max(0.0,f->paymentTotal-discount);
 const bool card=f->methodSelection==1;
 HWND paidInput=f->inputs[f->paymentField];
 EnableWindow(paidInput,!card);
 if(card&&txt(paidInput)!=sqlNum(amount))SetWindowTextW(paidInput,money(amount).c_str());
 const double received=real(txt(paidInput));
 std::wstring preview=Ui::choose(L"الإجمالي: ",L"Total: ")+money(amount)+Ui::choose(L" د.أ\n",L" JOD\n");
 if(card)preview+=Ui::choose(L"بطاقة — المبلغ المطلوب: ",L"Card - amount due: ")+money(amount)+Ui::choose(L" د.أ",L" JOD");
 else if(received>=amount)preview+=Ui::choose(L"الباقي للزبون: ",L"Change: ")+money(received-amount)+Ui::choose(L" د.أ",L" JOD");
 else preview+=Ui::choose(L"المتبقي للدفع: ",L"Amount due: ")+money(amount-received)+Ui::choose(L" د.أ",L" JOD");
 SetWindowTextW(f->paymentPreview,preview.c_str());
}
LRESULT CALLBACK formProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
 auto *f=(FormData*)GetWindowLongPtrW(h,GWLP_USERDATA);
 if(msg==WM_NCCREATE){auto *cs=(CREATESTRUCTW*)lp;SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)cs->lpCreateParams);return TRUE;}
 if(!f)return DefWindowProcW(h,msg,wp,lp);
 if(msg==WM_CREATE){
  f->hwnd=h;
  if(f->outputPicker){
   control(h,L"BUTTON",Ui::choose(L"طباعة الفاتورة",L"Print receipt"),BS_OWNERDRAW|WS_TABSTOP,24,18,512,62,ACT_PAPER);
   if(isAdmin())control(h,L"BUTTON",Ui::choose(L"حفظ كملف PDF",L"Save as PDF"),BS_OWNERDRAW|WS_TABSTOP,24,94,512,62,ACT_PDF);
   control(h,L"BUTTON",Ui::choose(L"إلغاء",L"Cancel"),BS_OWNERDRAW|WS_TABSTOP,24,isAdmin()?172:94,512,48,2);return 0;
  }
  if(f->userPicker){
   control(h,L"STATIC",Auth::configured()?Ui::choose(L"اختر الحساب لتسجيل الدخول",L"Select an account to sign in"):Ui::choose(L"ادخل Admin أولاً لتعيين كلمة مرور الدخول",L"Sign in as Admin first to set the sign-in password"),SS_CENTER,24,18,512,30);
   control(h,L"STATIC",Ui::choose(L"Admin1 للإدارة  |  User1 وUser2 وUser3 للبيع",L"Admin1 manages  |  User1, User2, User3 sell"),SS_CENTER,24,55,512,28);
   for(int i=0;i<ACCOUNT_COUNT;++i){
    auto rows=DB::query("SELECT display_name FROM users WHERE key="+DB::quote(ACCOUNT_KEYS[i])+" LIMIT 1");
    std::wstring label=rows.empty()?wide(ACCOUNT_KEYS[i]):W(rows.front(),"display_name");
    HWND account=control(h,L"BUTTON",label,BS_OWNERDRAW|WS_TABSTOP,24+(i%2)*264,92+(i/2)*75,248,64,ACT_PICK_USER+i);if(i>0&&!Auth::configured())EnableWindow(account,FALSE);
   }
   return 0;
  }
  const int startY=f->checkout?132:20;
  if(f->checkout){
   control(h,L"STATIC",Ui::choose(L"اختر طريقة الدفع",L"Select payment method"),SS_RIGHT,24,16,512,30);
   f->cashButton=control(h,L"BUTTON",Ui::choose(L"نقداً / Cash",L"Cash"),BS_AUTORADIOBUTTON|BS_PUSHLIKE|WS_GROUP|WS_TABSTOP,288,54,248,60,4);
   f->cardButton=control(h,L"BUTTON",Ui::choose(L"بطاقة / Card",L"Card"),BS_AUTORADIOBUTTON|BS_PUSHLIKE|WS_TABSTOP,24,54,248,60,5);
   SendMessageW(f->methodSelection==1?f->cardButton:f->cashButton,BM_SETCHECK,BST_CHECKED,0);
  }
  const int rowHeight=f->fields.size()>8?58:65;
  for(size_t i=0;i<f->fields.size();++i){
   const int y=startY+(int)i*rowHeight;
   if(!f->fields[i].checkbox)control(h,L"STATIC",f->fields[i].label,SS_RIGHT,24,y,512,24);
   int editWidth=(int)i==f->imageField?400:512;
   if(f->fields[i].checkbox){
    HWND input=control(h,L"BUTTON",f->fields[i].label,BS_AUTOCHECKBOX|WS_TABSTOP,24,y+25,512,34,1000+(int)i);
    SendMessageW(input,BM_SETCHECK,f->fields[i].initial=="1"?BST_CHECKED:BST_UNCHECKED,0);f->inputs.push_back(input);
   }else if(f->fields[i].date){
    // Unchecked box means the product has no expiry date.
    HWND input=control(h,DATETIMEPICK_CLASSW,L"",DTS_SHORTDATEFORMAT|DTS_SHOWNONE|WS_TABSTOP,24,y+24,editWidth,32,1000+(int)i);
    SendMessageW(input,DTM_SETFORMATW,0,(LPARAM)L"yyyy-MM-dd");
    SYSTEMTIME date{};int year=0,month=0,day=0;
    if(sscanf_s(f->fields[i].initial.c_str(),"%d-%d-%d",&year,&month,&day)==3){date.wYear=(WORD)year;date.wMonth=(WORD)month;date.wDay=(WORD)day;SendMessageW(input,DTM_SETSYSTEMTIME,GDT_VALID,(LPARAM)&date);}
    else SendMessageW(input,DTM_SETSYSTEMTIME,GDT_NONE,0);
    f->inputs.push_back(input);
   }else f->inputs.push_back(control(h,L"EDIT",wide(f->fields[i].initial),WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP|(f->fields[i].password?ES_PASSWORD:0),24,y+25,editWidth,34,1000+(int)i));
   if((int)i==f->imageField)button(h,Ui::choose(L"اختر صورة",L"Choose image"),436,y+20,100,ACT_BROWSE_IMAGE);
  }
  if(f->imageField>=0){
   control(h,L"STATIC",Ui::choose(L"معاينة الصورة",L"Image preview"),SS_CENTER,560,28,180,30);
   f->imagePreview=control(h,L"STATIC",L"",SS_BITMAP|SS_CENTERIMAGE,560,70,180,180);
   f->previewBitmap=galleryBitmap(f->fields[f->imageField].initial);
   SendMessageW(f->imagePreview,STM_SETIMAGE,IMAGE_BITMAP,(LPARAM)f->previewBitmap);
   control(h,L"STATIC",Ui::choose(L"اختر صورة المنتج من جهازك. الباركود لحفظ المنتج وقراءته فقط.",L"Choose a product image from your computer. The barcode is for storage and scanning."),SS_CENTER,550,270,200,80);
   if(f->inputs.size()>6){SetWindowLongPtrW(f->inputs[6],GWLP_USERDATA,(LONG_PTR)f);f->productBarcodeOriginal=(WNDPROC)SetWindowLongPtrW(f->inputs[6],GWLP_WNDPROC,(LONG_PTR)productBarcodeProc);}
  }
  int y=startY+10+(int)f->fields.size()*rowHeight;
  if(f->paymentTotal>=0&&f->paymentField>=0){f->paymentPreview=control(h,L"STATIC",L"",SS_RIGHT,24,y,512,66,2001);updatePaymentPreview(f);y+=78;}
  control(h,L"BUTTON",f->checkout?Ui::choose(L"تأكيد الدفع",L"Confirm payment"):(f->fields.size()==1&&f->fields[0].password)?Ui::choose(L"تأكيد",L"Confirm"):Ui::choose(L"حفظ",L"Save"),BS_OWNERDRAW|WS_TABSTOP,288,y,248,56,1);
  control(h,L"BUTTON",Ui::choose(L"إلغاء",L"Cancel"),BS_OWNERDRAW|WS_TABSTOP,24,y,248,56,2);
  return 0;
 }
 if(msg==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);FillRect((HDC)wp,&r,backgroundBrush);return 1;}
 if(msg==WM_CTLCOLORSTATIC){HDC dc=(HDC)wp;SetTextColor(dc,RGB(241,245,249));SetBkMode(dc,TRANSPARENT);return (LRESULT)backgroundBrush;}
 if(msg==WM_CTLCOLOREDIT||msg==WM_CTLCOLORLISTBOX){HDC dc=(HDC)wp;SetTextColor(dc,RGB(241,245,249));SetBkColor(dc,RGB(24,24,24));SetDCBrushColor(dc,RGB(24,24,24));return (LRESULT)GetStockObject(DC_BRUSH);}
 if(msg==WM_DRAWITEM){drawButton((const DRAWITEMSTRUCT*)lp);return TRUE;}
 if(msg==WM_COMMAND){
  const int id=LOWORD(wp);
  if(f->outputPicker){
   if(id==ACT_PAPER||(id==ACT_PDF&&isAdmin())){f->outputChoice=id==ACT_PDF?1:0;f->accepted=true;DestroyWindow(h);return 0;}
   if(id==2){DestroyWindow(h);return 0;}
   if(id==1){const int focused=GetDlgCtrlID(GetFocus());if(focused==ACT_PAPER||focused==ACT_PDF)SendMessageW(h,WM_COMMAND,MAKEWPARAM(focused,BN_CLICKED),(LPARAM)GetFocus());return 0;}
  }
  if(f->languagePicker){
   if(id==ACT_LANG_AR||id==ACT_LANG_EN){beginAccount(f,f->pendingAccount,id==ACT_LANG_EN);return 0;}
   if(id==ACT_LANG_BACK){f->languagePicker=false;f->pendingAccount.clear();SetWindowTextW(h,L"اختر الحساب / Choose account");for(HWND c=GetWindow(h,GW_CHILD);c;){HWND next=GetWindow(c,GW_HWNDNEXT);DestroyWindow(c);c=next;}SendMessageW(h,WM_CREATE,0,0);SetFocus(GetDlgItem(h,ACT_PICK_USER+1));return 0;}
   if(id==1){int focused=GetDlgCtrlID(GetFocus());if(focused==ACT_LANG_AR||focused==ACT_LANG_EN||focused==ACT_LANG_BACK)SendMessageW(h,WM_COMMAND,MAKEWPARAM(focused,BN_CLICKED),(LPARAM)GetFocus());return 0;}
   if(id==2){DestroyWindow(h);return 0;}
  }
  if(f->userPicker&&id>=ACT_PICK_USER&&id<ACT_PICK_USER+ACCOUNT_COUNT){
   const std::string key=ACCOUNT_KEYS[id-ACT_PICK_USER];
   Row account;if(!readAccountForLogin(key,account))return 0;
   if(value(account,"role")=="admin")beginAccount(f,key,false);
   else {f->pendingAccount=key;showLanguageChoices(f);}
   return 0;
  }
  if(f->userPicker&&(id==1||id==2)){
   if(id==2){DestroyWindow(h);return 0;}
   const int focused=GetDlgCtrlID(GetFocus());
   if(focused>=ACT_PICK_USER&&focused<ACT_PICK_USER+ACCOUNT_COUNT)SendMessageW(h,WM_COMMAND,MAKEWPARAM(focused,BN_CLICKED),(LPARAM)GetFocus());
   return 0;
  }
  if(f->checkout&&(id==4||id==5)){
   f->methodSelection=id==5?1:0;
   SendMessageW(f->cashButton,BM_SETCHECK,id==4?BST_CHECKED:BST_UNCHECKED,0);
   SendMessageW(f->cardButton,BM_SETCHECK,id==5?BST_CHECKED:BST_UNCHECKED,0);
   updatePaymentPreview(f);return 0;
  }
  if(id==ACT_BROWSE_IMAGE&&f->imageField>=0&&(size_t)f->imageField<f->inputs.size()){
   std::vector<wchar_t> path(32768,L'\0');OPENFILENAMEW ofn{};ofn.lStructSize=sizeof(ofn);ofn.hwndOwner=h;
   ofn.lpstrFilter=L"صور PNG/JPG/BMP/GIF/TIFF\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff\0كل الملفات\0*.*\0";
   ofn.lpstrFile=path.data();ofn.nMaxFile=(DWORD)path.size();ofn.Flags=OFN_EXPLORER|OFN_ENABLESIZING|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
   if(GetOpenFileNameW(&ofn)){
    std::wstring error;if(!Media::validate(path.data(),error)){MessageBoxW(h,error.c_str(),L"صورة المنتج",MB_OK|MB_ICONERROR);return 0;}
    SetWindowTextW(f->inputs[f->imageField],path.data());
    setProductPreview(f,path.data());
   }else if(CommDlgExtendedError()!=0)MessageBoxW(h,L"تعذر فتح نافذة الصور. جرب وضع الصورة في مجلد محلي ثم اختيارها.",L"صورة المنتج",MB_OK|MB_ICONERROR);
   return 0;
  }
  if(HIWORD(wp)==EN_CHANGE&&f->paymentPreview&&(id==1000+f->paymentField||id==1000+f->discountField)){updatePaymentPreview(f);return 0;}
  if(id==1||id==2){
   f->accepted=id==1;
   if(f->accepted)for(size_t i=0;i<f->fields.size();++i){
    if(f->fields[i].date){
     SYSTEMTIME date{};char text[16]{};
     if(SendMessageW(f->inputs[i],DTM_GETSYSTEMTIME,0,(LPARAM)&date)==GDT_VALID)sprintf_s(text,"%04u-%02u-%02u",(unsigned)date.wYear,(unsigned)date.wMonth,(unsigned)date.wDay);
     f->fields[i].initial=text;
    }else f->fields[i].initial=f->fields[i].checkbox?(SendMessageW(f->inputs[i],BM_GETCHECK,0,0)==BST_CHECKED?"1":"0"):txt(f->inputs[i]);
   }
   DestroyWindow(h);return 0;
  }
 }
 if(msg==WM_DESTROY){if(f->previewBitmap){if(f->imagePreview)SendMessageW(f->imagePreview,STM_SETIMAGE,IMAGE_BITMAP,0);DeleteObject(f->previewBitmap);f->previewBitmap=nullptr;}return 0;}
 if(msg==WM_CLOSE){DestroyWindow(h);return 0;}
 return DefWindowProcW(h,msg,wp,lp);
}
void clearSecrets(std::vector<Field> &fields){for(auto &field:fields)if(field.password&&!field.initial.empty()){SecureZeroMemory(field.initial.data(),field.initial.size());field.initial.clear();}}
bool form(std::wstring title,std::vector<Field> &fields,double paymentTotal=-1,int paymentField=-1,int discountField=-1,int imageField=-1,bool userPicker=false,int *paymentChoice=nullptr,int *receiptOutput=nullptr){
 FormData f;f.title=std::move(title);f.fields=fields;f.paymentTotal=paymentTotal;f.paymentField=paymentField;f.discountField=discountField;f.imageField=imageField;f.userPicker=userPicker;f.checkout=paymentChoice!=nullptr;f.outputPicker=receiptOutput!=nullptr;if(paymentChoice)f.methodSelection=*paymentChoice;
 const int contentHeight=userPicker?340:(f.outputPicker?(isAdmin()?240:160):(f.checkout?132:20)+10+(int)fields.size()*(fields.size()>8?58:65)+(paymentTotal>=0?78:0)+76);
 const DWORD style=WS_CAPTION|WS_SYSMENU|WS_POPUP,exStyle=WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT;
 RECT size{0,0,imageField>=0?770:560,contentHeight};AdjustWindowRectEx(&size,style,FALSE,exStyle);
 RECT owner{},work{};GetWindowRect(mainWindow,&owner);SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
 const int width=size.right-size.left,height=size.bottom-size.top;
 const int x=std::max((int)work.left,std::min((int)owner.left+((int)(owner.right-owner.left)-width)/2,(int)work.right-width));
 const int y=std::max((int)work.top,std::min((int)owner.top+((int)(owner.bottom-owner.top)-height)/2,(int)work.bottom-height));
 EnableWindow(mainWindow,FALSE);
 f.hwnd=CreateWindowExW(exStyle,FORM,f.title.c_str(),style|WS_VISIBLE,x,y,width,height,mainWindow,nullptr,instance,&f);
 if(!f.hwnd){EnableWindow(mainWindow,TRUE);return false;}
 SetFocus(GetDlgItem(f.hwnd,userPicker?ACT_PICK_USER+1:(f.outputPicker?ACT_PAPER:(f.checkout?4:1000))));
 MSG m{};while(IsWindow(f.hwnd)&&GetMessageW(&m,nullptr,0,0)>0){if(!IsDialogMessageW(f.hwnd,&m)){TranslateMessage(&m);DispatchMessageW(&m);}}
 EnableWindow(mainWindow,TRUE);SetForegroundWindow(mainWindow);
 if(f.accepted&&userPicker&&Auth::configured()){
  // Ask for the password before the session is opened. Cancel returns to the sign-in screen.
  Ui::english=f.pendingEnglish;
  for(;;){
   std::vector<Field> password={{Ui::choose(L"كلمة مرور الدخول",L"Sign-in password"),"",true}};
   if(!form(Ui::choose(L"تسجيل الدخول",L"Sign in"),password)){clearSecrets(password);f.accepted=false;break;}
   const bool correct=Auth::verifyLogoutPassword(password[0].initial);clearSecrets(password);
   if(correct)break;
   alert(Ui::choose(L"كلمة المرور غير صحيحة.",L"Incorrect password."),MB_OK|MB_ICONERROR);
  }
  if(!f.accepted)Ui::english=false;
 }
 if(f.accepted&&userPicker)f.accepted=activateAccount(f.pendingAccount,f.pendingEnglish);
 if(f.accepted){fields=std::move(f.fields);if(paymentChoice)*paymentChoice=f.methodSelection;if(receiptOutput)*receiptOutput=f.outputChoice;}
 return f.accepted;
}
bool configureLogoutPassword(){
 if(!isAdmin())return false;
 const bool existing=Auth::configured();std::vector<Field> fields;
 if(existing)fields.push_back({L"كلمة مرور الدخول الحالية","",true});
 fields.push_back({L"كلمة مرور الدخول الجديدة (4 أحرف على الأقل)","",true});fields.push_back({L"تأكيد الكلمة الجديدة","",true});
 if(!form(L"إعداد كلمة مرور الدخول — Admin",fields)){clearSecrets(fields);return false;}
 const size_t offset=existing?1:0;
 if(existing&&!Auth::verifyLogoutPassword(fields[0].initial)){clearSecrets(fields);alert(L"كلمة المرور الحالية غير صحيحة.",MB_OK|MB_ICONERROR);return false;}
 if(fields[offset].initial!=fields[offset+1].initial||wide(fields[offset].initial).size()<4){clearSecrets(fields);alert(L"أدخل كلمة من 4 أحرف على الأقل وتأكيداً مطابقاً.",MB_OK|MB_ICONWARNING);return false;}
 std::string error;const bool saved=Auth::setLogoutPassword(fields[offset].initial,error);clearSecrets(fields);
 if(!saved){alert(L"لم تُحفظ كلمة المرور: "+wide(error),MB_OK|MB_ICONERROR);return false;}
 alert(L"تم حفظ كلمة مرور الدخول. ستُطلب عند الدخول إلى أي حساب.");return true;
}
bool configureShiftPassword(){
 if(!isAdmin())return false;
 const bool existing=Auth::shiftConfigured();std::vector<Field> fields;
 if(existing)fields.push_back({L"كلمة مرور الشيفت الحالية","",true});
 fields.push_back({L"كلمة مرور الشيفت الجديدة (4 أحرف على الأقل)","",true});fields.push_back({L"تأكيد كلمة مرور الشيفت","",true});
 if(!form(L"إعداد كلمة مرور بدء الشيفت — Admin",fields)){clearSecrets(fields);return false;}
 const size_t offset=existing?1:0;
 if(existing&&!Auth::verifyShiftPassword(fields[0].initial)){clearSecrets(fields);alert(L"كلمة مرور الشيفت الحالية غير صحيحة.",MB_OK|MB_ICONERROR);return false;}
 if(fields[offset].initial!=fields[offset+1].initial||wide(fields[offset].initial).size()<4){clearSecrets(fields);alert(L"أدخل كلمة من 4 أحرف على الأقل وتأكيداً مطابقاً.",MB_OK|MB_ICONWARNING);return false;}
 std::string error;const bool saved=Auth::setShiftPassword(fields[offset].initial,error);clearSecrets(fields);
 if(!saved){alert(L"لم تُحفظ كلمة مرور الشيفت: "+wide(error),MB_OK|MB_ICONERROR);return false;}
 alert(L"تم حفظ كلمة مرور الشيفت. هي مستقلة عن كلمة مرور الخروج.");refresh();return true;
}
bool configureInvoicePassword(){
 if(!isAdmin())return false;
 const bool existing=Auth::invoiceConfigured();std::vector<Field> fields;
 if(existing)fields.push_back({L"كلمة مرور حذف الفاتورة الحالية","",true});
 fields.push_back({L"كلمة مرور حذف الفاتورة الجديدة (4 أحرف على الأقل)","",true});fields.push_back({L"تأكيد كلمة مرور حذف الفاتورة","",true});
 if(!form(L"إعداد كلمة مرور حذف الفاتورة — Admin",fields)){clearSecrets(fields);return false;}
 const size_t offset=existing?1:0;
 if(existing&&!Auth::verifyInvoicePassword(fields[0].initial)){clearSecrets(fields);alert(L"كلمة مرور حذف الفاتورة الحالية غير صحيحة.",MB_OK|MB_ICONERROR);return false;}
 if(fields[offset].initial!=fields[offset+1].initial||wide(fields[offset].initial).size()<4){clearSecrets(fields);alert(L"أدخل كلمة من 4 أحرف على الأقل وتأكيداً مطابقاً.",MB_OK|MB_ICONWARNING);return false;}
 std::string error;const bool saved=Auth::setInvoicePassword(fields[offset].initial,error);clearSecrets(fields);
 if(!saved){alert(L"لم تُحفظ كلمة مرور حذف الفاتورة: "+wide(error),MB_OK|MB_ICONERROR);return false;}
 alert(L"تم حفظ كلمة مرور حذف الفاتورة. هي مستقلة عن كلمة مرور الدخول.");refresh();return true;
}
void startShift(){
 if(!isAdmin()||!IsWindowEnabled(mainWindow)||currentShift>0)return;
 if(!Auth::shiftConfigured()){alert(L"يجب تعيين كلمة مرور بدء الشيفت من الإعدادات أولاً.",MB_OK|MB_ICONWARNING);return;}
 std::vector<Field> fields={{L"كلمة مرور الشيفت التي حددها Admin","",true}};
 if(!form(L"بدء الشيفت",fields)){clearSecrets(fields);return;}
 const bool correct=Auth::verifyShiftPassword(fields[0].initial);clearSecrets(fields);
 if(!correct){alert(L"كلمة مرور الشيفت غير صحيحة؛ لم يبدأ الشيفت.",MB_OK|MB_ICONERROR);return;}
 long long shift=0;std::string error;
 if(!Reports::beginShift(userKey,userName,now(),shift,error)){alert(L"تعذر بدء الشيفت: "+wide(error),MB_OK|MB_ICONERROR);return;}
 currentShift=shift;autoBackup();refresh();
}
int selected(){if(!table)return -1;return ListView_GetNextItem(table,-1,LVNI_SELECTED);}
Row selectedRow(){int index=selected();return index>=0&&index<(int)current.size()?current[index]:Row{};}
void applyCoupon(){
 if(!sessionActive||isAdmin()||!cartReview||cart.empty())return;
 std::vector<Field> fields={{Ui::choose(L"كود الخصم",L"Discount code"),appliedCoupon.code}};
 if(!form(Ui::choose(L"إدخال كود خصم",L"Enter discount code"),fields))return;
 Coupons::Coupon candidate;
 if(!Coupons::find(fields[0].initial,candidate)||!candidate.active){alert(Ui::choose(L"الكود غير صحيح أو غير مفعّل. راجع Admin.",L"This code is invalid or inactive. Contact Admin."),MB_OK|MB_ICONWARNING);return;}
 appliedCoupon=candidate;updateCart();
}
void editCoupon(bool editing){
 if(!isAdmin())return;
 const Row row=editing?selectedRow():Row{};if(editing&&row.empty()){alert(L"اختر كود الخصم أولاً.");return;}
 std::vector<Field> fields;
 fields.push_back({L"الكود: 3 أحرف إنجليزية و5 أرقام على الأقل، حتى 16 خانة",editing?value(row,"code"):""});
 fields.push_back({L"نسبة الخصم: من 5% إلى 100%",editing?Coupons::percent(static_cast<int>(number(row,"percent_bps"))):"5"});
 while(true){
  if(!form(editing?L"تعديل كود الخصم ونسبته":L"إنشاء كود خصم — مثال ABC12345",fields))return;
  const auto code=Coupons::normalize(fields[0].initial);
  if(!Coupons::validCode(code)){alert(L"الكود يجب أن يحتوي على 3 أحرف إنجليزية و5 أرقام على الأقل، ومجموعها لا يزيد عن 16 خانة، دون مسافات أو رموز.\nمثال صحيح: ABC12345",MB_OK|MB_ICONWARNING);continue;}
  int rate=0;if(!Coupons::parsePercent(fields.back().initial,rate)){alert(L"أدخل نسبة من 5% إلى 100% بخانتين عشريتين كحد أقصى. يمكن كتابة 5 أو 5% أو ٥٪.",MB_OK|MB_ICONWARNING);continue;}
  std::string error;
  const bool saved=editing?Coupons::update(isAdmin(),value(row,"code"),code,rate,error):Coupons::save(isAdmin(),code,rate,false,error);
  if(!saved){alert(L"تعذر حفظ كود الخصم:\n"+wide(error),MB_OK|MB_ICONERROR);continue;}
  autoBackup();refresh();if(!editing)alert(L"تم إنشاء الكود بحالة غير مفعّل. حدده واضغط تفعيل / تعطيل لإتاحته للزبائن.");return;
 }
}
void toggleCoupon(){
 if(!isAdmin())return;
 const Row row=selectedRow();if(row.empty()){alert(L"اختر كود الخصم أولاً.");return;}
 const bool active=number(row,"active")!=1;std::string error;
 if(!Coupons::setActive(isAdmin(),value(row,"code"),active,error)){alert(L"تعذر تغيير حالة الكود.\n"+wide(error),MB_OK|MB_ICONERROR);return;}
 autoBackup();refresh();
}
void deleteCoupon(){
 if(!isAdmin())return;
 const Row row=selectedRow();if(row.empty()){alert(L"اختر كود الخصم المراد حذفه أولاً.");return;}
 const std::wstring message=L"حذف كود الخصم نهائياً: "+W(row,"code")+L"\n\nلن يكون متاحاً للاستخدام بعد الحذف. تبقى بيانات الخصم في الفواتير السابقة كما هي.\n\nهل تريد الحذف؟";
 if(MessageBoxW(mainWindow,message.c_str(),L"حذف كود الخصم نهائياً",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;
 std::string error;if(!Coupons::erase(isAdmin(),value(row,"code"),error)){alert(L"تعذر حذف كود الخصم:\n"+wide(error),MB_OK|MB_ICONERROR);return;}
 autoBackup();refresh();
}
void columns(const std::vector<std::pair<std::wstring,int>> &cols){for(size_t i=0;i<cols.size();++i){LVCOLUMNW c{};c.mask=LVCF_TEXT|LVCF_WIDTH|LVCF_SUBITEM;c.cx=cols[i].second;c.pszText=const_cast<wchar_t*>(cols[i].first.c_str());c.iSubItem=(int)i;ListView_InsertColumn(table,(int)i,&c);}}
void append(const std::vector<std::wstring> &cells,int image=-1){int i=ListView_GetItemCount(table);for(size_t j=0;j<cells.size();++j){LVITEMW item{};item.mask=LVIF_TEXT|((j==0&&image>=0)?LVIF_IMAGE:0);item.iImage=image;item.iItem=i;item.iSubItem=(int)j;item.pszText=const_cast<wchar_t*>(cells[j].c_str());if(!j)ListView_InsertItem(table,&item);else ListView_SetItem(table,&item);}}
HBITMAP galleryBitmap(const std::string &path,int side){
 Gdiplus::Bitmap canvas(side,side,PixelFormat32bppARGB);
 {
  Gdiplus::Graphics graphics(&canvas);graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);graphics.Clear(Gdiplus::Color(255,24,24,24));
  bool loaded=false;
  if(!path.empty()){
   Gdiplus::Image image(wide(path).c_str());
   if(image.GetLastStatus()==Gdiplus::Ok&&image.GetWidth()>0&&image.GetHeight()>0){
    double scale=(side-12.0)/std::max(image.GetWidth(),image.GetHeight());int w=(int)(image.GetWidth()*scale),h=(int)(image.GetHeight()*scale);
    graphics.DrawImage(&image,(side-w)/2,(side-h)/2,w,h);loaded=true;
   }
  }
  if(!loaded){
   graphics.ScaleTransform((Gdiplus::REAL)side/180.0f,(Gdiplus::REAL)side/180.0f);
   Gdiplus::Pen edge(Gdiplus::Color(255,164,189,174),4);Gdiplus::SolidBrush fill(Gdiplus::Color(255,217,233,222));
   graphics.FillEllipse(&fill,48,32,84,80);graphics.DrawEllipse(&edge,48,32,84,80);
   Gdiplus::SolidBrush base(Gdiplus::Color(255,22,132,87));Gdiplus::Point points[]={{25,150},{62,99},{86,120},{112,80},{157,150}};graphics.FillPolygon(&base,points,5);
  }
 }
 HBITMAP bitmap=nullptr;canvas.GetHBITMAP(Gdiplus::Color(255,24,24,24),&bitmap);return bitmap;
}
void layoutGallery(){
 if(!galleryWindow)return;
 RECT r{};GetClientRect(galleryWindow,&r);
 constexpr int gap=14;const int cardHeight=isAdmin()?244:284;
 const int width=std::max(1,((int)r.right-4*gap)/3),rows=((int)productButtons.size()+2)/3;
 const int totalHeight=gap+rows*(cardHeight+gap),height=(int)r.bottom;
 galleryScroll=std::max(0,std::min(galleryScroll,std::max(0,totalHeight-height)));
 SCROLLINFO si{};si.cbSize=sizeof(si);si.fMask=SIF_RANGE|SIF_PAGE|SIF_POS|SIF_DISABLENOSCROLL;si.nMin=0;si.nMax=std::max(0,totalHeight-1);si.nPage=(UINT)std::max(0,height);si.nPos=galleryScroll;SetScrollInfo(galleryWindow,SB_VERT,&si,TRUE);
 for(size_t i=0;i<productButtons.size();++i){
  // Three columns; reading order follows the session language.
  const int col=Ui::english?(int)(i%3):2-(int)(i%3),row=(int)(i/3);
  MoveWindow(productButtons[i],gap+col*(width+gap),gap+row*(cardHeight+gap)-galleryScroll,width,cardHeight,TRUE);
 }
 InvalidateRect(galleryWindow,nullptr,TRUE);
}
void drawProductCard(const DRAWITEMSTRUCT *d){
 const size_t i=(size_t)GetWindowLongPtrW(d->hwndItem,GWLP_USERDATA);
 if(i>=current.size())return;
 RECT r=d->rcItem;const bool pressed=(d->itemState&ODS_SELECTED)!=0;
 int inCart=0;for(const auto &row:cart)if(value(row,"id")==value(current[i],"id"))inCart=integer(value(row,"qty"));
 const bool available=number(current[i],"stock_limited")==0||number(current[i],"stock")>0;
 HBRUSH fill=CreateSolidBrush((pressed||inCart>0)?RGB(22,70,64):RGB(24,24,24));HPEN border=CreatePen(PS_SOLID,(d->itemState&ODS_FOCUS)?3:1,((d->itemState&ODS_FOCUS)||inCart>0)?RGB(94,234,212):RGB(82,82,91));
 HGDIOBJ oldBrush=SelectObject(d->hDC,fill),oldPen=SelectObject(d->hDC,border);
 RoundRect(d->hDC,1,1,r.right-1,r.bottom-1,16,16);
 SelectObject(d->hDC,oldBrush);SelectObject(d->hDC,oldPen);DeleteObject(fill);DeleteObject(border);
 const int imageSize=std::min(150,(int)r.right-24),imageX=((int)r.right-imageSize)/2;
 if(i<productBitmaps.size()&&productBitmaps[i]){
  HDC memory=CreateCompatibleDC(d->hDC);HGDIOBJ oldImage=SelectObject(memory,productBitmaps[i]);
  const int oldMode=SetStretchBltMode(d->hDC,HALFTONE);SetBrushOrgEx(d->hDC,0,0,nullptr);
  StretchBlt(d->hDC,imageX,10,imageSize,imageSize,memory,0,0,180,180,SRCCOPY);
  SetStretchBltMode(d->hDC,oldMode);SelectObject(memory,oldImage);DeleteDC(memory);
 }
 SetBkMode(d->hDC,TRANSPARENT);SetTextColor(d->hDC,RGB(241,245,249));HFONT oldFont=(HFONT)SelectObject(d->hDC,buttonFont);
 RECT name{10,164,r.right-10,210};std::wstring label=W(current[i],"name");
 DrawTextW(d->hDC,label.c_str(),-1,&name,DT_CENTER|DT_WORDBREAK|DT_END_ELLIPSIS|(Ui::english?0:DT_RTLREADING));
 SetTextColor(d->hDC,RGB(94,234,212));RECT price{8,212,r.right-8,240};std::wstring amount=money(number(current[i],"price"))+Ui::choose(L" د.أ",L" JOD");
 DrawTextW(d->hDC,amount.c_str(),-1,&price,DT_CENTER|DT_VCENTER|DT_SINGLELINE|(Ui::english?0:DT_RTLREADING));
 if(!isAdmin()){
  RECT action{10,246,r.right-10,274};HBRUSH actionBrush=CreateSolidBrush(available?RGB(15,94,89):RGB(63,63,70));
  HGDIOBJ oldActionBrush=SelectObject(d->hDC,actionBrush),oldActionPen=SelectObject(d->hDC,GetStockObject(NULL_PEN));
  RoundRect(d->hDC,action.left,action.top,action.right,action.bottom,10,10);SelectObject(d->hDC,oldActionBrush);SelectObject(d->hDC,oldActionPen);DeleteObject(actionBrush);
  SetTextColor(d->hDC,RGB(255,255,255));DrawTextW(d->hDC,available?Ui::choose(L"+ إضافة للسلة",L"+ Add to cart"):Ui::choose(L"نفد المخزون",L"Sold out"),-1,&action,DT_CENTER|DT_VCENTER|DT_SINGLELINE|(Ui::english?0:DT_RTLREADING));
  if(inCart>0){RECT badge{r.right-70,10,r.right-10,40};HBRUSH badgeBrush=CreateSolidBrush(RGB(15,94,89));HGDIOBJ ob=SelectObject(d->hDC,badgeBrush),op=SelectObject(d->hDC,GetStockObject(NULL_PEN));RoundRect(d->hDC,badge.left,badge.top,badge.right,badge.bottom,12,12);SelectObject(d->hDC,ob);SelectObject(d->hDC,op);DeleteObject(badgeBrush);const std::wstring count=L"× "+std::to_wstring(inCart);DrawTextW(d->hDC,count.c_str(),-1,&badge,DT_CENTER|DT_VCENTER|DT_SINGLELINE);}
 }
 SelectObject(d->hDC,oldFont);
}
LRESULT CALLBACK galleryProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
 switch(msg){
 case WM_CREATE:galleryWindow=h;return 0;
 case WM_SIZE:layoutGallery();return 0;
 case WM_ERASEBKGND:{RECT r{};GetClientRect(h,&r);FillRect((HDC)wp,&r,backgroundBrush);return 1;}
 case WM_PAINT:{PAINTSTRUCT ps{};HDC dc=BeginPaint(h,&ps);if(current.empty()){
  RECT r{};GetClientRect(h,&r);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(241,245,249));HFONT old=(HFONT)SelectObject(dc,buttonFont);
  DrawTextW(dc,productFilter.empty()&&selectedCategory.empty()?Ui::choose(L"لا توجد منتجات حالياً. أضفها من حساب Admin.",L"No products yet. Ask Admin to add products."):Ui::choose(L"لا توجد منتجات مطابقة للبحث أو التصنيف.",L"No products match this search or category."),-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_RTLREADING);SelectObject(dc,old);
 }EndPaint(h,&ps);return 0;}
 case WM_DRAWITEM:drawProductCard((const DRAWITEMSTRUCT*)lp);return TRUE;
 case WM_COMMAND:if(LOWORD(wp)==ACT_PICK_PRODUCT&&(HIWORD(wp)==BN_CLICKED||HIWORD(wp)==BN_DOUBLECLICKED)){
  const size_t i=(size_t)GetWindowLongPtrW((HWND)lp,GWLP_USERDATA);
  if(i<current.size())PostMessageW(mainWindow,ADD_PRODUCT_MESSAGE,(WPARAM)integer(value(current[i],"id")),0);
  return 0;
 }break;
 case WM_MOUSEWHEEL:galleryScroll-=(int)(short)HIWORD(wp)*86/WHEEL_DELTA;layoutGallery();return 0;
 case WM_VSCROLL:{
  RECT r{};GetClientRect(h,&r);SCROLLINFO si{};si.cbSize=sizeof(si);si.fMask=SIF_TRACKPOS;GetScrollInfo(h,SB_VERT,&si);
  switch(LOWORD(wp)){
   case SB_LINEUP:galleryScroll-=64;break;case SB_LINEDOWN:galleryScroll+=64;break;
   case SB_PAGEUP:galleryScroll-=std::max(64,(int)r.bottom-30);break;case SB_PAGEDOWN:galleryScroll+=std::max(64,(int)r.bottom-30);break;
   case SB_THUMBTRACK:case SB_THUMBPOSITION:galleryScroll=si.nTrackPos;break;
   case SB_TOP:galleryScroll=0;break;case SB_BOTTOM:galleryScroll=2147483647;break;
  }layoutGallery();return 0;
 }
 }
 return DefWindowProcW(h,msg,wp,lp);
}
void clearPage(){
 KillTimer(mainWindow,2);KillTimer(mainWindow,3);
 for(HWND h=GetWindow(mainWindow,GW_CHILD);h;){HWND next=GetWindow(h,GW_HWNDNEXT);DestroyWindow(h);h=next;}
 for(HBITMAP bitmap:productBitmaps)if(bitmap)DeleteObject(bitmap);
 productBitmaps.clear();productButtons.clear();cartImageKeys.clear();cartImageIndices.clear();
 if(adminProductImages){ImageList_Destroy(adminProductImages);adminProductImages=nullptr;}
 if(cartRowImages){ImageList_Destroy(cartRowImages);cartRowImages=nullptr;}
 table=nullptr;cartTable=nullptr;barcodeBox=nullptr;totalLabel=nullptr;galleryWindow=nullptr;checkoutButton=nullptr;removeButton=nullptr;increaseButton=nullptr;decreaseButton=nullptr;barcodeEditOriginal=nullptr;searchBox=nullptr;categoryBox=nullptr;categoryList=nullptr;galleryScroll=0;
}
int stockThreshold(){return std::max(0,std::min(999999,integer(DB::setting("low_stock_threshold","5"))));}
int lowStockCount(){const auto rows=DB::query("SELECT COUNT(*) n FROM products WHERE stock_limited=1 AND stock<="+std::to_string(stockThreshold()));return rows.empty()?0:(int)number(rows.front(),"n");}
std::wstring inventoryStatus(const Row &row){
 if(number(row,"stock_limited")==0)return L"غير محدود";
 if(number(row,"stock")<=0)return L"نفد المخزون";
 return number(row,"stock")<=stockThreshold()?L"قارب النفاد":L"متوفر";
}
int expiringCount(){const auto rows=DB::query(std::string("SELECT COUNT(*) n FROM products WHERE ")+EXPIRING_WHERE);return rows.empty()?0:(int)number(rows.front(),"n");}
int warehouseAlertCount(){const auto rows=DB::query("SELECT COUNT(*) n FROM products WHERE (stock_limited=1 AND stock<="+std::to_string(stockThreshold())+") OR ("+EXPIRING_WHERE+")");return rows.empty()?0:(int)number(rows.front(),"n");}
// Returns an empty string when the product has no expiry date.
std::wstring expiryStatus(const Row &row){
 const std::string date=value(row,"expiry_date");if(date.empty())return L"";
 const auto rows=DB::query("SELECT date('now','localtime') today,date('now','localtime','+2 months') soon");if(rows.empty())return L"";
 if(date<value(rows.front(),"today"))return Ui::choose(L"منتهي الصلاحية",L"Expired");
 return date<=value(rows.front(),"soon")?Ui::choose(L"قارب الانتهاء",L"Expiring soon"):Ui::choose(L"صالح",L"Valid");
}
bool expiryAlert(const Row &row){
 if(value(row,"expiry_date").empty()||(number(row,"stock_limited")!=0&&number(row,"stock")<=0))return false;
 const auto status=expiryStatus(row);return status!=Ui::choose(L"صالح",L"Valid");
}
void notifyExpiry(){
 if(!sessionActive)return;
 const auto rows=DB::query(std::string("SELECT * FROM products WHERE ")+EXPIRING_WHERE+" ORDER BY expiry_date,name");
 if(rows.empty())return;
 std::wstring message=Ui::choose(L"منتجات منتهية الصلاحية أو تنتهي خلال شهرين: ",L"Products expired or expiring within two months: ")+std::to_wstring(rows.size())+L"\n";
 for(size_t i=0;i<rows.size()&&i<10;++i)message+=L"\n• "+W(rows[i],"name")+L"  —  "+W(rows[i],"expiry_date")+L"  ("+expiryStatus(rows[i])+L")";
 if(rows.size()>10)message+=Ui::choose(L"\n\nوغيرها: ",L"\n\nMore: ")+std::to_wstring(rows.size()-10);
 alert(message,MB_OK|MB_ICONWARNING);
}
int adminThumbnail(const Row &row){
 if(!adminProductImages)return -1;
 HBITMAP bitmap=galleryBitmap(value(row,"image_path"),56);if(!bitmap)return -1;
 const int image=ImageList_Add(adminProductImages,bitmap,nullptr);DeleteObject(bitmap);return image;
}
void attachAdminImages(){adminProductImages=ImageList_Create(56,56,ILC_COLOR32,1,1);ListView_SetImageList(table,adminProductImages,LVSIL_SMALL);}
void nav(){
 RECT r{};GetClientRect(mainWindow,&r);
 control(mainWindow,L"BUTTON",Ui::choose(L"خروج من البرنامج",L"Exit app"),BS_OWNERDRAW|WS_TABSTOP,(int)r.right-180,14,160,42,ACT_EXIT_APP);
 control(mainWindow,L"BUTTON",Ui::choose(L"تسجيل الخروج",L"Sign out"),BS_OWNERDRAW|WS_TABSTOP,(int)r.right-356,14,164,42,ACT_SWITCH_USER);
 if(!isAdmin())control(mainWindow,L"BUTTON",Ui::english?L"العربية":L"English",BS_OWNERDRAW|WS_TABSTOP,(int)r.right-496,14,128,42,ACT_LANGUAGE);
 if(isAdmin()){
  if(SHOW_SHIFTS){HWND shiftButton=control(mainWindow,L"BUTTON",currentShift>0?L"الشيفت نشط":L"بدء الشيفت",BS_OWNERDRAW|WS_TABSTOP,12,592,156,56,ACT_START_SHIFT);EnableWindow(shiftButton,currentShift==0);}
  const std::wstring names[]={L"لوحة التحكم",L"شاشة البيع",L"قائمة المنتجات",L"حالات البيع",L"الذمم",L"المستودعات"+(warehouseAlertCount()>0?L" ("+std::to_wstring(warehouseAlertCount())+L")":L""),L"الشيفتات",L"أكواد الخصم",L"توقعات المبيعات",L"الإعدادات"};
  const int ids[]={NAV_DASHBOARD,NAV_SALE,NAV_PRODUCTS,NAV_INVOICES,NAV_DEBTS,NAV_WAREHOUSE,NAV_SHIFTS,NAV_COUPONS,NAV_FORECAST,NAV_SETTINGS};
  for(int i=0,slot=0;i<10;++i){
   if((!SHOW_SHIFTS&&ids[i]==NAV_SHIFTS)||(!SHOW_COUPONS&&ids[i]==NAV_COUPONS))continue;
   control(mainWindow,L"BUTTON",names[i],BS_OWNERDRAW|WS_TABSTOP,12,96+slot++*48,160,42,ids[i]);
  }
 }
}
void syncCartImages(){
 if(!cartRowImages)return;
 std::vector<std::string> keys;for(const auto &row:cart)keys.push_back(value(row,"id")+"|"+value(row,"image_path"));
 if(keys==cartImageKeys)return;
 ImageList_RemoveAll(cartRowImages);cartImageIndices.clear();
 for(const auto &row:cart){
  HBITMAP thumbnail=galleryBitmap(value(row,"image_path"),56);
  cartImageIndices.push_back(thumbnail?ImageList_Add(cartRowImages,thumbnail,nullptr):-1);
  if(thumbnail)DeleteObject(thumbnail);
 }
 cartImageKeys=std::move(keys);
}
void updateCart(){
 if(!cartTable)return;
 int selectedIndex=ListView_GetNextItem(cartTable,-1,LVNI_SELECTED);
 SendMessageW(cartTable,WM_SETREDRAW,FALSE,0);ListView_DeleteAllItems(cartTable);syncCartImages();
 double total=0;
 for(size_t i=0;i<cart.size();++i){
  const auto &r=cart[i];double amount=number(r,"price")*number(r,"qty");total+=amount;
  std::vector<std::wstring> cells=cartReview&&!isAdmin()?std::vector<std::wstring>{W(r,"name"),money(number(r,"price")),W(r,"qty"),money(amount)}:std::vector<std::wstring>{W(r,"name"),W(r,"qty"),money(amount)};
  for(size_t j=0;j<cells.size();++j){LVITEMW item{};item.mask=LVIF_TEXT|(j==0?LVIF_IMAGE:0);item.iImage=i<cartImageIndices.size()?cartImageIndices[i]:-1;item.iItem=(int)i;item.iSubItem=(int)j;item.pszText=const_cast<wchar_t*>(cells[j].c_str());if(j==0)ListView_InsertItem(cartTable,&item);else ListView_SetItem(cartTable,&item);}
 }
 if(!cart.empty()){
  selectedIndex=selectedIndex<0?(int)cart.size()-1:std::min(selectedIndex,(int)cart.size()-1);
  ListView_SetItemState(cartTable,selectedIndex,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
 }
 SendMessageW(cartTable,WM_SETREDRAW,TRUE,0);InvalidateRect(cartTable,nullptr,TRUE);
 total=cartSubtotal();if(cart.empty())appliedCoupon={};
 if(!appliedCoupon.code.empty()){Coupons::Coupon latest;if(Coupons::find(appliedCoupon.code,latest)&&latest.active)appliedCoupon=latest;else appliedCoupon={};}
 const double reduction=Coupons::discount(total,appliedCoupon.basisPoints);
 SetWindowTextW(totalLabel,(Ui::choose(L"الإجمالي: ",L"Total: ")+money(total-reduction)+Ui::choose(L" د.أ",L" JOD")).c_str());
 if(HWND label=GetDlgItem(mainWindow,948))SetWindowTextW(label,(appliedCoupon.code.empty()?std::wstring(Ui::choose(L"لم يُطبق كود خصم",L"No discount code applied")):wide(appliedCoupon.code)+L" ("+wide(Coupons::percent(appliedCoupon.basisPoints))+L"%)  -"+money(reduction)+Ui::choose(L" د.أ",L" JOD")).c_str());
 if(HWND apply=GetDlgItem(mainWindow,ACT_COUPON))EnableWindow(apply,!cart.empty());
 if(HWND clear=GetDlgItem(mainWindow,ACT_CLEAR_COUPON))EnableWindow(clear,!appliedCoupon.code.empty());
 EnableWindow(checkoutButton,!cart.empty()&&(!SHOW_SHIFTS||!isAdmin()||currentShift>0));EnableWindow(removeButton,!cart.empty());EnableWindow(increaseButton,!cart.empty());EnableWindow(decreaseButton,!cart.empty());
 if(HWND quantity=GetDlgItem(mainWindow,ACT_SET_QUANTITY))EnableWindow(quantity,!cart.empty());
 if(HWND empty=GetDlgItem(mainWindow,946))ShowWindow(empty,cart.empty()?SW_SHOW:SW_HIDE);
 for(HWND card:productButtons)InvalidateRect(card,nullptr,TRUE);
 if(SHOW_CART_REVIEW&&!isAdmin()&&!cartReview){size_t count=0;for(const auto &row:cart)count+=(size_t)integer(value(row,"qty"));SetWindowTextW(checkoutButton,(std::wstring(Ui::choose(L"عرض السلة",L"View cart"))+L" ("+std::to_wstring(count)+L")").c_str());if(HWND title=GetDlgItem(mainWindow,942))SetWindowTextW(title,(std::wstring(Ui::choose(L"سلتك",L"Your cart"))+L" ("+std::to_wstring(count)+L")").c_str());}
}
void layoutCartReview(){
 RECT r{};GetClientRect(mainWindow,&r);const int left=40,right=(int)r.right-40,width=right-left,bottom=(int)r.bottom;
 MoveWindow(cartTable,left,184,width,std::max(100,bottom-452),TRUE);
 const int numeric=std::min(150,width/5);ListView_SetColumnWidth(cartTable,0,width-3*numeric-24);for(int i=1;i<4;++i)ListView_SetColumnWidth(cartTable,i,numeric);
 MoveWindow(GetDlgItem(mainWindow,ACT_BACK_PRODUCTS),left,108,220,56,TRUE);
 const int actionTop=bottom-250;
 MoveWindow(increaseButton,left,actionTop,100,56,TRUE);MoveWindow(decreaseButton,left+112,actionTop,100,56,TRUE);
 MoveWindow(GetDlgItem(mainWindow,ACT_SET_QUANTITY),left+224,actionTop,184,56,TRUE);MoveWindow(removeButton,left+420,actionTop,184,56,TRUE);
 MoveWindow(GetDlgItem(mainWindow,ACT_COUPON),left,bottom-182,220,48,TRUE);
 MoveWindow(GetDlgItem(mainWindow,ACT_CLEAR_COUPON),left+232,bottom-182,160,48,TRUE);
 MoveWindow(GetDlgItem(mainWindow,948),left+408,bottom-182,width-408,48,TRUE);
 MoveWindow(totalLabel,left,bottom-124,width,42,TRUE);MoveWindow(checkoutButton,right-340,bottom-72,340,54,TRUE);
 MoveWindow(GetDlgItem(mainWindow,945),left+250,110,std::max(200,width-250),44,TRUE);
 MoveWindow(GetDlgItem(mainWindow,946),left,190,width,60,TRUE);
}
void createCartReview(){
 control(mainWindow,L"STATIC",Ui::choose(L"راجع السلة ثم اضغط الشراء",L"Review your cart, then select Buy"),SS_RIGHT,0,0,400,44,945);
 control(mainWindow,L"BUTTON",Ui::choose(L"إضافة منتجات",L"Add more products"),BS_OWNERDRAW|WS_TABSTOP,0,0,220,56,ACT_BACK_PRODUCTS);
 cartTable=control(mainWindow,WC_LISTVIEWW,L"",LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|WS_BORDER|WS_TABSTOP,40,184,800,240,801);
 ListView_SetExtendedListViewStyle(cartTable,LVS_EX_FULLROWSELECT|LVS_EX_GRIDLINES|LVS_EX_DOUBLEBUFFER);
 ListView_SetBkColor(cartTable,RGB(24,24,24));ListView_SetTextBkColor(cartTable,RGB(24,24,24));ListView_SetTextColor(cartTable,RGB(241,245,249));
 cartRowImages=ImageList_Create(56,56,ILC_COLOR32,1,1);ListView_SetImageList(cartTable,cartRowImages,LVSIL_SMALL);
 const wchar_t *titles[]={Ui::choose(L"المنتج",L"Product"),Ui::choose(L"سعر القطعة",L"Unit price"),Ui::choose(L"الكمية",L"Quantity"),Ui::choose(L"المجموع",L"Total")};
 for(int i=0;i<4;++i){LVCOLUMNW c{};c.mask=LVCF_TEXT|LVCF_WIDTH|LVCF_SUBITEM;c.cx=150;c.pszText=const_cast<wchar_t*>(titles[i]);c.iSubItem=i;ListView_InsertColumn(cartTable,i,&c);}
 increaseButton=control(mainWindow,L"BUTTON",L"+ 1",BS_OWNERDRAW|WS_TABSTOP,0,0,100,56,ACT_INCREASE);
 decreaseButton=control(mainWindow,L"BUTTON",L"− 1",BS_OWNERDRAW|WS_TABSTOP,0,0,100,56,ACT_DECREASE);
 control(mainWindow,L"BUTTON",Ui::choose(L"تعديل العدد",L"Edit quantity"),BS_OWNERDRAW|WS_TABSTOP,0,0,184,56,ACT_SET_QUANTITY);
 removeButton=control(mainWindow,L"BUTTON",Ui::choose(L"حذف المنتج",L"Remove product"),BS_OWNERDRAW|WS_TABSTOP,0,0,184,56,ACT_REMOVE_CART);
 if(SHOW_COUPONS)control(mainWindow,L"BUTTON",Ui::choose(L"إدخال كود خصم",L"Enter discount code"),BS_OWNERDRAW|WS_TABSTOP,0,0,220,48,ACT_COUPON);
 control(mainWindow,L"BUTTON",Ui::choose(L"إزالة الكود",L"Remove code"),BS_OWNERDRAW|WS_TABSTOP,0,0,160,48,ACT_CLEAR_COUPON);
 control(mainWindow,L"STATIC",L"",SS_RIGHT,0,0,500,48,948);
 totalLabel=control(mainWindow,L"STATIC",L"",SS_RIGHT,0,0,340,42,901);
 checkoutButton=control(mainWindow,L"BUTTON",Ui::choose(L"الشراء",L"Buy"),BS_OWNERDRAW|WS_TABSTOP,0,0,340,60,ACT_CHECKOUT);
 control(mainWindow,L"STATIC",Ui::choose(L"السلة فارغة. اضغط إضافة منتجات للمتابعة.",L"Your cart is empty. Select Add more products to continue."),SS_CENTER,40,190,800,60,946);
 layoutCartReview();updateCart();
}
int saleLeft(){return isAdmin()?204:184;}
void layoutSale(){
 if(!galleryWindow)return;
 RECT r{};GetClientRect(mainWindow,&r);const int bottom=(int)r.bottom,right=(int)r.right,cartX=right-356,left=saleLeft();
 const int galleryTop=196,gridWidth=cartX-left-16;
 MoveWindow(galleryWindow,left,galleryTop,std::max(300,gridWidth),std::max(150,bottom-galleryTop-18),TRUE);
 MoveWindow(cartTable,cartX,148,336,std::max(100,bottom-376),TRUE);
 MoveWindow(increaseButton,cartX,bottom-212,78,54,TRUE);MoveWindow(decreaseButton,cartX+86,bottom-212,78,54,TRUE);MoveWindow(GetDlgItem(mainWindow,ACT_SET_QUANTITY),cartX+172,bottom-212,78,54,TRUE);MoveWindow(removeButton,cartX+258,bottom-212,78,54,TRUE);
 MoveWindow(totalLabel,cartX,bottom-142,336,42,TRUE);MoveWindow(checkoutButton,cartX,bottom-86,336,66,TRUE);
 HWND heading=GetDlgItem(mainWindow,942);if(heading)MoveWindow(heading,cartX,100,336,34,TRUE);
 MoveWindow(searchBox,left,98,std::max(180,gridWidth-194),40,TRUE);
 MoveWindow(GetDlgItem(mainWindow,ACT_REFRESH),left+gridWidth-184,98,184,40,TRUE);
 if(categoryList)MoveWindow(categoryList,12,206,156,std::max(100,bottom-226),TRUE);
 if(categoryBox)MoveWindow(categoryBox,left,148,std::max(150,gridWidth/2-8),250,TRUE);
 if(HWND hint=GetDlgItem(mainWindow,943))MoveWindow(hint,left,150,std::max(150,gridWidth/2-8),32,TRUE);
 if(barcodeBox)MoveWindow(barcodeBox,left+gridWidth/2+8,148,std::max(150,gridWidth/2-8),36,TRUE);
}
void filterProducts(){
 if(!galleryWindow)return;
 for(HWND h:productButtons)DestroyWindow(h);productButtons.clear();
 for(HBITMAP b:productBitmaps)if(b)DeleteObject(b);productBitmaps.clear();
 std::string where="1=1";
 if(!selectedCategory.empty())where+=" AND category="+DB::quote(selectedCategory);
 if(!productFilter.empty())where+=" AND (name LIKE "+DB::quote("%"+productFilter+"%")+" OR barcode="+DB::quote(productFilter)+")";
 current=DB::query("SELECT * FROM products WHERE "+where+" ORDER BY name");
 for(size_t i=0;i<current.size();++i){
  productBitmaps.push_back(galleryBitmap(value(current[i],"image_path")));
  const std::wstring name=W(current[i],"name")+L" — "+money(number(current[i],"price"))+Ui::choose(L" د.أ",L" JOD");
  HWND card=control(galleryWindow,L"BUTTON",name,BS_OWNERDRAW|WS_TABSTOP,0,0,200,244,ACT_PICK_PRODUCT);
  SetWindowLongPtrW(card,GWLP_USERDATA,(LONG_PTR)i);EnableWindow(card,number(current[i],"stock_limited")==0||number(current[i],"stock")>0);productButtons.push_back(card);
 }
 galleryScroll=0;layoutGallery();
}
std::wstring saleStatus(const Row &r){
 if(value(r,"sale_status")=="void")return L"ملغاة";
 if(number(r,"remaining_debt")>0.001)return number(r,"paid_amount")>0?L"مدفوعة جزئياً":L"ذمة مستحقة";
 return number(r,"manual")!=0?L"ذمة مسددة":L"مكتملة";
}
void list(){
 RECT r{};GetClientRect(mainWindow,&r);table=control(mainWindow,WC_LISTVIEWW,L"",LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|WS_BORDER|WS_TABSTOP,204,206,std::max(800,(int)r.right-224),std::max(220,(int)r.bottom-226),800);
 ListView_SetExtendedListViewStyle(table,LVS_EX_FULLROWSELECT|LVS_EX_GRIDLINES|LVS_EX_DOUBLEBUFFER);ListView_SetBkColor(table,RGB(24,24,24));ListView_SetTextBkColor(table,RGB(24,24,24));ListView_SetTextColor(table,RGB(241,245,249));
}
int dashboardChartHeight(int h){return std::max(150,std::min(220,h-586));}
void layoutDashboardTable(){
 if(!table)return;
 RECT r{};GetClientRect(mainWindow,&r);const int top=420+dashboardChartHeight((int)r.bottom)+44;
 MoveWindow(table,204,top,std::max(700,(int)r.right-224),std::max(80,(int)r.bottom-top-18),TRUE);
}
void refresh(){
 if(!mainWindow)return;
 updateWindowTitle();clearPage();current.clear();categoryNames.clear();
 if(!sessionActive){control(mainWindow,L"BUTTON",Ui::choose(L"اختيار حساب / تسجيل الدخول",L"Choose account / Sign in"),BS_OWNERDRAW|WS_TABSTOP,240,220,520,76,ACT_LOGIN);RECT client{};GetClientRect(mainWindow,&client);control(mainWindow,L"BUTTON",Ui::choose(L"خروج من البرنامج",L"Exit app"),BS_OWNERDRAW|WS_TABSTOP,(int)client.right-180,14,160,42,ACT_EXIT_APP);InvalidateRect(mainWindow,nullptr,TRUE);return;}
 if(!isAdmin())page=0;
 nav();
 if(!isAdmin()&&page==0&&cartReview){createCartReview();InvalidateRect(mainWindow,nullptr,TRUE);return;}
 if(page==0){
  const int left=saleLeft();
  searchBox=control(mainWindow,L"EDIT",wide(productFilter),WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP,left,98,280,40,ACT_SEARCH);
  SendMessageW(searchBox,EM_SETCUEBANNER,TRUE,(LPARAM)(isAdmin()?Ui::choose(L"ابحث عن منتج أو باركود...",L"Search products or barcodes..."):Ui::choose(L"ابحث عن منتج...",L"Search products...")));
  control(mainWindow,L"BUTTON",Ui::choose(L"البحث عن المنتج",L"Find product"),BS_OWNERDRAW|WS_TABSTOP,left+290,98,184,40,ACT_REFRESH);
  categoryNames.push_back(Ui::choose(L"كل المنتجات",L"All products"));for(const Row &r:DB::query("SELECT DISTINCT category FROM products WHERE category<>'' ORDER BY category"))categoryNames.push_back(W(r,"category"));
  int category=0;for(size_t i=1;i<categoryNames.size();++i)if(utf8(categoryNames[i])==selectedCategory)category=(int)i;
  if(category==0)selectedCategory.clear();
  if(isAdmin()){
   categoryBox=control(mainWindow,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL|WS_TABSTOP,left,148,210,250,ACT_CATEGORIES);
   for(const auto &name:categoryNames)SendMessageW(categoryBox,CB_ADDSTRING,0,(LPARAM)name.c_str());SendMessageW(categoryBox,CB_SETCURSEL,category,0);
  }else{
   control(mainWindow,L"STATIC",Ui::choose(L"اختر منتجاتك ثم ادفع",L"Pick items, then pay"),SS_CENTER,left,150,210,32,943);
   control(mainWindow,L"STATIC",Ui::choose(L"التصنيفات",L"Categories"),SS_CENTER,12,164,156,30);
   categoryList=control(mainWindow,L"LISTBOX",L"",LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|WS_VSCROLL|WS_TABSTOP,12,206,156,400,ACT_CATEGORY_LIST);
   for(const auto &name:categoryNames)SendMessageW(categoryList,LB_ADDSTRING,0,(LPARAM)name.c_str());SendMessageW(categoryList,LB_SETITEMHEIGHT,0,54);SendMessageW(categoryList,LB_SETCURSEL,category,0);
  }
  // Available to both roles; a scanner acts like a keyboard followed by Enter.
  barcodeBox=control(mainWindow,L"EDIT",L"",WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP,left+220,148,210,36,910);
  SendMessageW(barcodeBox,EM_SETCUEBANNER,TRUE,(LPARAM)Ui::choose(L"الباركود ثم Enter",L"Scan barcode, then Enter"));
  barcodeEditOriginal=(WNDPROC)SetWindowLongPtrW(barcodeBox,GWLP_WNDPROC,(LONG_PTR)barcodeEditProc);
  galleryWindow=CreateWindowExW(WS_EX_CONTROLPARENT,GALLERY,L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|WS_CLIPCHILDREN,left,154,650,450,mainWindow,nullptr,instance,nullptr);
  control(mainWindow,L"STATIC",Ui::choose(L"الطلب الحالي",L"Current order"),SS_RIGHT,740,100,336,34,942);
  cartTable=control(mainWindow,WC_LISTVIEWW,L"",LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|WS_BORDER|WS_TABSTOP,740,148,336,260,801);
  ListView_SetExtendedListViewStyle(cartTable,LVS_EX_FULLROWSELECT|LVS_EX_GRIDLINES|LVS_EX_DOUBLEBUFFER);
  ListView_SetBkColor(cartTable,RGB(24,24,24));ListView_SetTextBkColor(cartTable,RGB(24,24,24));ListView_SetTextColor(cartTable,RGB(241,245,249));
  cartRowImages=ImageList_Create(56,56,ILC_COLOR32,1,1);ListView_SetImageList(cartTable,cartRowImages,LVSIL_SMALL);
  const std::vector<std::pair<std::wstring,int>> cols={{Ui::choose(L"المنتج",L"Product"),180},{Ui::choose(L"الكمية",L"Quantity"),55},{Ui::choose(L"المبلغ",L"Amount"),80}};
  for(size_t i=0;i<cols.size();++i){LVCOLUMNW c{};c.mask=LVCF_TEXT|LVCF_WIDTH|LVCF_SUBITEM;c.cx=cols[i].second;c.pszText=const_cast<wchar_t*>(cols[i].first.c_str());c.iSubItem=(int)i;ListView_InsertColumn(cartTable,(int)i,&c);}
  increaseButton=control(mainWindow,L"BUTTON",L"+ 1",BS_OWNERDRAW|WS_TABSTOP,0,0,102,54,ACT_INCREASE);
  decreaseButton=control(mainWindow,L"BUTTON",L"− 1",BS_OWNERDRAW|WS_TABSTOP,0,0,102,54,ACT_DECREASE);
  removeButton=control(mainWindow,L"BUTTON",Ui::choose(L"حذف",L"Remove"),BS_OWNERDRAW|WS_TABSTOP,0,0,102,54,ACT_REMOVE_CART);
  totalLabel=control(mainWindow,L"STATIC",L"",SS_RIGHT,0,0,336,42,901);
  checkoutButton=control(mainWindow,L"BUTTON",Ui::choose(L"الدفع وإتمام الطلب",L"Proceed to payment"),BS_OWNERDRAW|WS_TABSTOP,0,0,336,66,ACT_CHECKOUT);
  control(mainWindow,L"BUTTON",Ui::choose(L"العدد",L"Qty"),BS_OWNERDRAW|WS_TABSTOP,0,0,78,54,ACT_SET_QUANTITY);
  if(SHOW_CART_REVIEW&&!isAdmin()){
   ShowWindow(GetDlgItem(mainWindow,ACT_SET_QUANTITY),SW_HIDE);ShowWindow(increaseButton,SW_HIDE);ShowWindow(decreaseButton,SW_HIDE);ShowWindow(removeButton,SW_HIDE);
   SetWindowLongPtrW(checkoutButton,GWLP_ID,ACT_VIEW_CART);
  }
  layoutSale();filterProducts();updateCart();
 }else if(page==1){
  control(mainWindow,L"STATIC",L"قائمة المنتجات",SS_RIGHT,204,90,500,36);
  button(mainWindow,L"إضافة منتج",204,146,160,ACT_ADD);button(mainWindow,L"تعديل",380,146,110,ACT_EDIT);button(mainWindow,Ui::choose(L"حذف",L"Remove"),506,146,110,ACT_DELETE);
  list();attachAdminImages();columns({{Ui::choose(L"المنتج",L"Product"),270},{L"ID",60},{L"سعر البيع",105},{L"الجملة",95},{L"التكلفة",95},{L"المخزون",85},{L"التصنيف",125},{L"الباركود",135},{L"الصورة المحفوظة",180},{L"تاريخ الصلاحية",130}});
  current=DB::query("SELECT * FROM products ORDER BY name");for(const auto &r:current)append({W(r,"name"),W(r,"id"),money(number(r,"price")),money(number(r,"wholesale_price")),money(number(r,"cost_price")),W(r,"stock"),W(r,"category"),W(r,"barcode"),W(r,"image_path"),W(r,"expiry_date")},adminThumbnail(r));
 }else if(page==2){
  control(mainWindow,L"STATIC",L"حالات البيع والفواتير",SS_RIGHT,204,90,500,36);
  button(mainWindow,L"حذف الفاتورة",204,146,160,ACT_DELETE);button(mainWindow,L"تحديث",370,146,110,ACT_REFRESH);button(mainWindow,L"طباعة / PDF",496,146,180,ACT_PRINT);button(mainWindow,L"حفظ نسخة المبيعات",692,146,220,ACT_BACKUP);
  list();columns({{L"الطلب",145},{L"الحالة",110},{L"الحساب",115},{L"الإجمالي",100},{L"المستلم",95},{L"المتبقي للعميل",135},{L"ذمة مستحقة",110},{L"الطريقة",100},{L"التاريخ",160},{L"رقم الفاتورة",120}});
  current=DB::query("SELECT * FROM invoices ORDER BY id DESC");for(const auto &r:current)append({value(r,"order_no").empty()?W(r,"invoice_no"):W(r,"order_no"),saleStatus(r),W(r,"seller_name"),money(number(r,"grand_total")),money(number(r,"paid_amount")+number(r,"change_amount")),money(number(r,"change_amount")),money(number(r,"remaining_debt")),paymentName(r),W(r,"date"),W(r,"invoice_no")});
 }else if(page==3){
  control(mainWindow,L"STATIC",L"الذمم والمبالغ المستحقة",SS_RIGHT,204,90,600,36);
  button(mainWindow,L"إضافة ذمة يدوية",204,146,190,ACT_ADD);button(mainWindow,L"تسديد دفعة",410,146,150,ACT_PAY);
  list();columns({{L"رقم",125},{L"الزبون",200},{L"الهاتف",160},{L"المتبقي",120},{L"التاريخ",185}});
  current=DB::query("SELECT * FROM invoices WHERE remaining_debt>0.001 AND sale_status<>'void' ORDER BY date DESC");for(const auto &r:current)append({W(r,"invoice_no"),W(r,"customer"),W(r,"customer_phone"),money(number(r,"remaining_debt")),W(r,"date")});
 }else if(page==4){
  control(mainWindow,L"STATIC",L"إعدادات المتجر والمستخدمين",SS_RIGHT,204,90,650,36);
  button(mainWindow,L"بيانات المتجر",204,150,190,ACT_EDIT);button(mainWindow,L"تغيير اسم الحساب",410,150,230,ACT_ADD);
  button(mainWindow,L"كلمة مرور الدخول",656,150,230,ACT_LOGOUT_PASSWORD);
  button(mainWindow,L"كلمة مرور حذف الفاتورة",204,210,300,ACT_INVOICE_PASSWORD);
  button(mainWindow,L"حفظ نسخة المبيعات",520,210,270,ACT_BACKUP);
  button(mainWindow,L"بداية جديدة — مسح المنتجات والمبيعات",204,270,440,ACT_FRESH_START);
  button(mainWindow,L"استرجاع نسخة المبيعات",660,270,376,ACT_RESTORE);
  control(mainWindow,L"STATIC",L"Admin 1 للإدارة وUser 1 وUser 2 وUser 3 للبيع — الدخول بكلمة المرور",SS_RIGHT,204,340,830,44);
  control(mainWindow,L"STATIC",L"Admin يحدد كلمة مرور الدخول وكلمة مرور حذف الفاتورة بشكل مستقل.",SS_RIGHT,204,404,780,44);
 }else if(page==5){
  const std::string day=now().substr(0,10);dashboardBestSeller=Reports::bestSeller(day);Reports::summarize("substr(i.date,1,10)="+DB::quote(day),dashboardStats);
  Reports::summarize("substr(i.date,1,10)=date("+DB::quote(day)+",'-1 day')",previousStats);
  auto open=DB::query("SELECT COUNT(*) n FROM shifts WHERE status='open'");dashboardOpenShifts=open.empty()?0:(int)number(open.front(),"n");
  chartDays=DB::query("WITH RECURSIVE days(d) AS (SELECT date("+DB::quote(day)+",'-6 day') UNION ALL SELECT date(d,'+1 day') FROM days WHERE d<"+DB::quote(day)+") SELECT d,COALESCE((SELECT SUM(grand_total) FROM invoices WHERE manual=0 AND sale_status<>'void' AND substr(date,1,10)=d),0) sales FROM days");
  list();columns({{L"رقم الطلب",155},{L"الحساب",150},{L"الحالة",120},{Ui::choose(L"المبلغ",L"Amount"),125},{L"الدفع",110},{L"التاريخ",175}});
  current=DB::query("SELECT * FROM invoices WHERE manual=0 AND substr(date,1,10)="+DB::quote(day)+" ORDER BY id DESC LIMIT 30");
  for(const auto &r:current)append({value(r,"order_no").empty()?W(r,"invoice_no"):W(r,"order_no"),W(r,"seller_name"),saleStatus(r),money(number(r,"grand_total")),paymentName(r),W(r,"date")});layoutDashboardTable();
 }else if(page==6){
  control(mainWindow,L"STATIC",L"الشيفتات وملخصات البيع",SS_RIGHT,204,90,600,36);
  button(mainWindow,L"عرض ملخص الشيفت",204,146,230,ACT_SHIFT_DETAILS);button(mainWindow,L"تحديث",450,146,120,ACT_REFRESH);
  list();columns({{L"رقم",65},{L"الحساب",150},{L"الحالة",95},{L"البداية",170},{L"النهاية",170},{L"الطلبات",85},{L"المبيعات",115},{L"الربح الإجمالي",130},{L"هامش الربح %",120},{Ui::choose(L"نقداً",L"Cash"),110},{Ui::choose(L"بطاقة",L"Card"),110}});
  current=DB::query("SELECT * FROM shifts ORDER BY id DESC");
  for(const auto &r:current){Reports::Stats st;if(value(r,"status")=="open")Reports::shiftStats(std::stoll(value(r,"id")),now().substr(0,10),st);else {Row row;Reports::loadShift(std::stoll(value(r,"id")),row,st);}
   append({W(r,"id"),W(r,"user_name"),value(r,"status")=="open"?L"مفتوح":L"مغلق",W(r,"opened_at"),W(r,"closed_at"),std::to_wstring(st.orders),money(st.sales),money(st.profit),money(st.margin),money(st.cash),money(st.card)});
  }
 }else if(page==7){
  const int low=lowStockCount(),expiring=expiringCount();
  control(mainWindow,L"STATIC",low+expiring>0?L"تنبيه المستودعات — مخزون منخفض: "+std::to_wstring(low)+L"  |  صلاحية: "+std::to_wstring(expiring):L"المستودعات — لا توجد تنبيهات حالياً",SS_RIGHT,204,90,820,40,947);
  button(mainWindow,L"حد تنبيه المخزون",204,146,210,ACT_STOCK_THRESHOLD);button(mainWindow,L"تحديث",430,146,120,ACT_REFRESH);
  control(mainWindow,L"STATIC",L"حد التنبيه: "+std::to_wstring(stockThreshold())+L" قطع أو أقل",SS_RIGHT,580,146,400,40);
  list();attachAdminImages();columns({{L"المنتج",230},{L"المخزون الحالي",120},{L"حالة المخزون",130},{L"تاريخ الصلاحية",130},{L"حالة الصلاحية",140},{L"التصنيف",130},{L"الباركود",150},{L"ID",60}});
  current=DB::query(std::string("SELECT * FROM products ORDER BY CASE WHEN ")+EXPIRING_WHERE+" THEN 0 WHEN stock_limited=1 AND stock<=0 THEN 1 WHEN stock_limited=1 AND stock<="+std::to_string(stockThreshold())+" THEN 2 ELSE 3 END,name");
  for(const auto &row:current)append({W(row,"name"),number(row,"stock_limited")==0?L"غير محدود":W(row,"stock"),inventoryStatus(row),value(row,"expiry_date").empty()?L"—":W(row,"expiry_date"),value(row,"expiry_date").empty()?L"—":expiryStatus(row),W(row,"category"),W(row,"barcode"),W(row,"id")},adminThumbnail(row));
 }else if(page==8){
  control(mainWindow,L"STATIC",L"أكواد الخصم — الإدارة فقط",SS_RIGHT,204,90,700,36);
  button(mainWindow,L"إنشاء كود",204,146,130,ACT_ADD);button(mainWindow,L"تعديل كود الخصم",346,146,180,ACT_EDIT);button(mainWindow,L"حذف الكود",538,146,140,ACT_DELETE);button(mainWindow,L"تفعيل / تعطيل",690,146,160,ACT_COUPON_TOGGLE);button(mainWindow,L"تحديث",862,146,110,ACT_REFRESH);
  list();columns({{L"كود الخصم",220},{L"النسبة %",130},{L"الحالة",160},{L"آخر تعديل",240}});
  current=DB::query("SELECT * FROM discount_codes ORDER BY active DESC,code");
  for(const auto &row:current){
   const bool compliant=Coupons::validCode(Coupons::normalize(value(row,"code")))&&number(row,"percent_bps")>=500&&number(row,"percent_bps")<=10000;
   append({W(row,"code"),wide(Coupons::percent(static_cast<int>(number(row,"percent_bps")))),!compliant?L"غير مطابق للشروط":number(row,"active")==1?L"مفعّل":L"غير مفعّل",W(row,"updated_at")});
  }
 }else if(page==9){
  control(mainWindow,L"STATIC",forecastDemo?L"عرض تعليمي — بيانات مولّدة وليست مبيعات المتجر":L"توقع المبيعات واقتراح إعادة التعبئة — 7 أيام",SS_RIGHT,204,90,820,36,953);
  button(mainWindow,L"البيانات الفعلية",204,146,190,ACT_REFRESH);button(mainWindow,L"تجربة تعليمية",406,146,170,ACT_DEMO_FORECAST);
  Forecast::Report report;std::string error;
  const bool analyzed=forecastDemo?Forecast::demo(now().substr(0,10),report,error):Forecast::analyze(now().substr(0,10),report,error);
  if(!analyzed)control(mainWindow,L"STATIC",L"تعذر تحليل المبيعات: "+wide(error),SS_RIGHT,204,206,820,80);
  else{
   const auto info=L"البيانات حتى "+wide(report.trainingEnd)+L" | صالح: "+std::to_wstring(report.eligible)+L" / "+std::to_wstring(report.products.size())+L" | اختير النموذج: "+std::to_wstring(report.modelsSelected)+L" | الحد الأدنى 35 يوماً";
   control(mainWindow,L"STATIC",info,SS_RIGHT,592,140,448,58);
   if(report.products.empty())control(mainWindow,L"STATIC",L"لا توجد منتجات بعد. أضف منتجات وسجّل مبيعات فعلية ليتمكن النموذج من التعلم.",SS_RIGHT,204,206,820,80);
   else{
    list();columns({{L"المنتج",200},{L"أيام التاريخ",95},{L"المتوقع / 7 أيام",145},{L"المخزون",100},{L"إعادة التعبئة",125},{L"الطريقة المختارة",175},{L"MAE النموذج",115},{L"MAE الأسبوع السابق",155}});
    for(const auto &product:report.products){
     const auto &prediction=product.prediction;const bool ready=prediction.status==Forecast::Status::ready;
     const std::wstring method=prediction.status==Forecast::Status::insufficient?L"بيانات غير كافية":prediction.status==Forecast::Status::invalid?L"راجع بيانات المنتج":prediction.usesModel?L"انحدار خطي متعلّم":L"مرجع الأسبوع السابق";
     std::wostringstream amount;amount<<std::fixed<<std::setprecision(0)<<product.reorder;
     append({wide(product.name),std::to_wstring(prediction.historyDays),ready?money(prediction.units):L"—",product.stockLimited?money(product.stock):L"غير محدود",ready&&product.stockLimited?amount.str():L"—",method,ready&&prediction.modelAvailable?money(prediction.modelMae):L"—",ready?money(prediction.baselineMae):L"—"});
    }
   }
  }
 }
 InvalidateRect(mainWindow,nullptr,TRUE);if(page==0&&barcodeBox)SetFocus(barcodeBox);
}
void paintText(HDC dc,const std::wstring &text,RECT r,HFONT useFont,COLORREF color,UINT flags=DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_RTLREADING){
 if(Ui::english){flags&=~DT_RTLREADING;if(flags&DT_RIGHT){flags&=~DT_RIGHT;flags|=DT_LEFT;}}
 HFONT old=(HFONT)SelectObject(dc,useFont);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,color);DrawTextW(dc,text.c_str(),-1,&r,flags);SelectObject(dc,old);
}
void panel(HDC dc,RECT r,COLORREF color){HBRUSH b=CreateSolidBrush(color);HPEN p=CreatePen(PS_SOLID,1,RGB(63,63,70));HGDIOBJ ob=SelectObject(dc,b),op=SelectObject(dc,p);RoundRect(dc,r.left,r.top,r.right,r.bottom,12,12);SelectObject(dc,ob);SelectObject(dc,op);DeleteObject(b);DeleteObject(p);}
void metric(HDC dc,RECT r,const std::wstring &label,const std::wstring &value,COLORREF bg,bool colored){
 panel(dc,r,bg);const COLORREF ink=colored?RGB(255,255,255):RGB(241,245,249);
 paintText(dc,label,{r.left+12,r.top+10,r.right-12,r.top+38},font,ink);
 paintText(dc,value,{r.left+12,r.top+40,r.right-12,r.bottom-10},titleFont,ink);
}
void drawDashboard(HDC dc,const RECT &client){
 const int left=204,right=(int)client.right-20,width=right-left,gap=14,cardWidth=(width-gap*3)/4;
 const COLORREF ink=RGB(241,245,249),muted=RGB(186,193,204);
 paintText(dc,L"مرحباً، "+wide(userName)+L" — ملخص اليوم",{left,84,right,120},titleFont,ink);
 const wchar_t *titles[]={L"إجمالي المبيعات (د.أ)",L"الربح الإجمالي (د.أ)",L"هامش الربح",L"الطلبات المكتملة"};
 const std::wstring values[]={money(dashboardStats.sales),money(dashboardStats.profit),money(dashboardStats.margin)+L" %",std::to_wstring(dashboardStats.orders)};
 const COLORREF colors[]={RGB(148,77,14),RGB(14,46,69),RGB(15,94,89),RGB(37,99,235)};
 for(int i=0;i<4;++i)metric(dc,{left+i*(cardWidth+gap),132,left+i*(cardWidth+gap)+cardWidth,230},titles[i],values[i],colors[i],true);
 const wchar_t *summaryLabels[]={L"نقد المبيعات (د.أ)",L"البطاقات (د.أ)",L"عمليات ملغاة",SHOW_SHIFTS?L"شيفتات مفتوحة":L"قرب الانتهاء"};
 const std::wstring numbers[]={money(dashboardStats.cash),money(dashboardStats.card),std::to_wstring(dashboardStats.voids),std::to_wstring(SHOW_SHIFTS?dashboardOpenShifts:expiringCount())};
 for(int i=0;i<4;++i)metric(dc,{left+i*(cardWidth+gap),244,left+i*(cardWidth+gap)+cardWidth,320},summaryLabels[i],numbers[i],RGB(24,24,24),false);
 panel(dc,{left,334,right,406},RGB(24,24,24));
 paintText(dc,L"السلعة الأكثر شراءً اليوم",{left+16,340,right-16,368},font,RGB(186,193,204));
 const std::wstring topProduct=dashboardBestSeller.empty()?L"لا توجد مبيعات اليوم":W(dashboardBestSeller,"name")+L"  —  "+W(dashboardBestSeller,"units")+L" قطعة";
 paintText(dc,topProduct,{left+16,370,right-16,402},buttonFont,RGB(94,234,212));
 const int chartTop=420,height=dashboardChartHeight((int)client.bottom),split=left+(width*65)/100;
 panel(dc,{left,chartTop,split-8,chartTop+height},RGB(24,24,24));panel(dc,{split+8,chartTop,right,chartTop+height},RGB(24,24,24));
 paintText(dc,L"المبيعات خلال 7 أيام (د.أ)",{left+16,chartTop+8,split-24,chartTop+34},buttonFont,ink);
 const int baseline=chartTop+height-30,plotHeight=height-74,barWidth=std::max(16,(split-left-72)/10),step=(split-left-48)/7;
 double maximum=1;for(const auto &r:chartDays)maximum=std::max(maximum,number(r,"sales"));
 for(size_t i=0;i<chartDays.size();++i){const int x=left+28+(int)i*step,h=(int)(number(chartDays[i],"sales")/maximum*plotHeight);RECT bar{x,baseline-h,x+barWidth,baseline};HBRUSH b=CreateSolidBrush(RGB(15,94,89));FillRect(dc,&bar,b);DeleteObject(b);
  paintText(dc,W(chartDays[i],"d").substr(5),{x-12,baseline+2,x+barWidth+12,baseline+26},font,muted,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
 }
 paintText(dc,L"حالات البيع والأداء",{split+20,chartTop+8,right-16,chartTop+36},buttonFont,ink);
 std::wstring comparison=previousStats.sales>0?L"التغير عن أمس: "+money(100*(dashboardStats.sales-previousStats.sales)/previousStats.sales)+L" %":L"المقارنة: لا توجد مبيعات أمس";
 paintText(dc,comparison,{split+20,chartTop+43,right-16,chartTop+72},font,muted);
 paintText(dc,L"متوسط الطلب: "+money(dashboardStats.orders?dashboardStats.sales/dashboardStats.orders:0)+Ui::choose(L" د.أ",L" JOD"),{split+20,chartTop+76,right-16,chartTop+105},font,ink);
 paintText(dc,L"القطع المباعة: "+std::to_wstring(dashboardStats.units)+L"   |   الملغاة: "+std::to_wstring(dashboardStats.voids),{split+20,chartTop+108,right-16,chartTop+137},font,ink);
 if(height>175)paintText(dc,L"الربح قبل المصروفات؛ يعتمد على تكلفة المنتج",{split+20,chartTop+141,right-16,chartTop+height-10},font,muted,DT_RIGHT|DT_WORDBREAK|DT_RTLREADING);
 paintText(dc,L"آخر عمليات البيع اليوم",{left,chartTop+height+8,right,chartTop+height+36},buttonFont,ink);
}
void drawHeader(HWND h){
 PAINTSTRUCT ps{};HDC dc=BeginPaint(h,&ps);RECT r{};GetClientRect(h,&r);RECT band{0,0,r.right,72};HBRUSH header=CreateSolidBrush(RGB(0,0,0));FillRect(dc,&band,header);DeleteObject(header);HBRUSH white=CreateSolidBrush(RGB(24,24,24));
 if(isAdmin()){RECT side{0,72,184,r.bottom};FillRect(dc,&side,white);paintText(dc,L"الإدارة",{16,74,168,96},font,RGB(186,193,204));}
 DeleteObject(white);paintText(dc,storeTitle(),{20,12,350,58},titleFont,RGB(255,255,255),DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
 std::wstring account=sessionActive?wide(userName)+(isAdmin()?L"  |  Admin":L"  |  User"):std::wstring(Ui::choose(L"مرحباً بك",L"Welcome"));
 if(isAdmin()&&currentShift>0)account+=Ui::choose(L"  •  الشيفت ",L"  |  Shift ")+std::to_wstring(currentShift);
 paintText(dc,account,{366,18,r.right-(isAdmin()?376:516),56},font,RGB(226,232,240));
 if(isAdmin()&&page==5)drawDashboard(dc,r);
 if(!sessionActive)paintText(dc,Ui::choose(L"انتهت الجلسة — اختر حساباً لبدء العمل",L"Session ended - select an account to start"),{220,120,r.right-50,180},titleFont,RGB(241,245,249));
 EndPaint(h,&ps);
}
void drawButton(const DRAWITEMSTRUCT *d){
 const int id=GetDlgCtrlID(d->hwndItem);COLORREF fill=RGB(38,38,38),text=RGB(241,245,249);
 if(id>=NAV_SALE&&id<=NAV_FORECAST){if(id-NAV_SALE==page){fill=RGB(15,94,89);text=RGB(255,255,255);}}
 else if(id==ACT_EXIT_APP){fill=RGB(127,29,29);text=RGB(255,255,255);}
 else if(id==ACT_DELETE||id==ACT_REMOVE_CART||id==ACT_FRESH_START){fill=RGB(173,61,65);text=RGB(255,255,255);}
 else if(id==1||id==ACT_ADD||id==ACT_ADD_CART||id==ACT_CHECKOUT||id==ACT_VIEW_CART||id==ACT_START_SHIFT||id==ACT_PAY||id==ACT_INCREASE||id==ACT_LANG_AR||id==ACT_LANG_EN){fill=RGB(15,94,89);text=RGB(255,255,255);}
 else{fill=RGB(38,38,38);text=RGB(241,245,249);}
 if(d->itemState&ODS_DISABLED){fill=RGB(38,38,38);text=RGB(136,136,136);}
 if(d->itemState&ODS_SELECTED){fill=RGB(17,61,85);text=RGB(255,255,255);}
 if(d->itemState&ODS_HOTLIGHT){fill=RGB(17,61,85);text=RGB(255,255,255);}
 RECT r=d->rcItem;InflateRect(&r,-1,-1);HBRUSH b=CreateSolidBrush(fill);HPEN p=CreatePen(PS_SOLID,1,fill);HGDIOBJ ob=SelectObject(d->hDC,b),op=SelectObject(d->hDC,p);
 RoundRect(d->hDC,r.left,r.top,r.right,r.bottom,10,10);SelectObject(d->hDC,ob);SelectObject(d->hDC,op);DeleteObject(b);DeleteObject(p);
 wchar_t label[256]{};GetWindowTextW(d->hwndItem,label,256);SetBkMode(d->hDC,TRANSPARENT);SetTextColor(d->hDC,text);HFONT of=(HFONT)SelectObject(d->hDC,(id>=NAV_SALE&&id<=NAV_FORECAST)?font:buttonFont);
 DrawTextW(d->hDC,label,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|(Ui::english?0:DT_RTLREADING));if(d->itemState&ODS_FOCUS){RECT focus=r;InflateRect(&focus,-5,-5);DrawFocusRect(d->hDC,&focus);}SelectObject(d->hDC,of);
}
std::string barcodeWhere(const std::string &code);
bool saveProduct(bool edit,const std::string &initialBarcode=""){
 // Users may create only through a missing barcode on the sale page.
 const bool barcodeCreate=sessionActive&&userRole=="user"&&page==0&&!cartReview&&!edit&&!initialBarcode.empty();
 if(!isAdmin()&&!barcodeCreate)return false;
 Row r=edit?selectedRow():Row{};
 if(edit&&r.empty()){alert(Ui::choose(L"اختر منتجاً أولاً",L"Select a product first"));return false;}
 if(!edit)r["barcode"]=Barcode::normalize(initialBarcode);
 std::vector<Field> f={{Ui::choose(L"اسم المنتج",L"Product name"),value(r,"name")},{Ui::choose(L"سعر المفرق",L"Retail price"),value(r,"price")},{Ui::choose(L"سعر الجملة",L"Wholesale price"),value(r,"wholesale_price")},{Ui::choose(L"سعر التكلفة",L"Cost price"),value(r,"cost_price")},{edit?Ui::choose(L"كمية المخزون (0 = نافد عند تفعيل التتبّع)",L"Stock quantity (0 = sold out when tracked)"):Ui::choose(L"المخزون (0 = غير محدود للمنتج الجديد)",L"Stock (0 = unlimited for a new product)"),value(r,"stock")},{Ui::choose(L"التصنيف",L"Category"),value(r,"category")},{Ui::choose(L"الباركود (اختياري)",L"Barcode (optional)"),value(r,"barcode")},{Ui::choose(L"صورة المنتج",L"Product image"),value(r,"image_path")}};
 if(edit)f.push_back({Ui::choose(L"تتبّع المخزون — ألغِ التحديد لجعل المنتج غير محدود",L"Track stock - uncheck for unlimited stock"),integer(value(r,"stock_limited"))!=0?"1":"0",false,true});
 const size_t expiryField=f.size();
 f.push_back({Ui::choose(L"تاريخ الصلاحية (اختياري)",L"Expiry date (optional)"),value(r,"expiry_date"),false,false,true});
 if(!form(edit?Ui::choose(L"تعديل منتج",L"Edit product"):Ui::choose(L"إضافة منتج",L"Add product"),f,-1,-1,-1,7))return false;
 if(f[0].initial.empty()||real(f[1].initial)<0||real(f[2].initial)<0||real(f[3].initial)<0||integer(f[4].initial)<0){alert(Ui::choose(L"تحقق من الاسم والأسعار والمخزون",L"Check the name, prices and stock"));return false;}
 if(edit&&f[8].initial!="0"&&f[8].initial!="1"){alert(Ui::choose(L"قيمة تتبّع المخزون غير صحيحة.",L"Invalid stock tracking value."),MB_OK|MB_ICONWARNING);return false;}
 f[6].initial=Barcode::normalize(f[6].initial);
 if(!f[6].initial.empty()){
  const auto duplicate=DB::query("SELECT id FROM products WHERE "+barcodeWhere(f[6].initial)+(edit?" AND id<>"+value(r,"id"):"")+" LIMIT 1");
  if(!DB::error().empty()){dbError();return false;}
  if(!duplicate.empty()){alert(Ui::choose(L"هذا الباركود مستخدم لمنتج آخر.",L"This barcode belongs to another product."),MB_OK|MB_ICONWARNING);return false;}
 }
 std::wstring storedImage;bool newImage=false;
 if(!f[7].initial.empty()){
  std::wstring error;const auto images=std::filesystem::path(DB::path()).parent_path()/L"images";
  if(!Media::importImage(wide(f[7].initial),images.wstring(),storedImage,newImage,error)){alert(error,MB_OK|MB_ICONERROR);return false;}
  f[7].initial=utf8(storedImage);
 }
 std::string values=DB::quote(f[0].initial)+","+sqlNum(real(f[1].initial))+","+sqlNum(real(f[2].initial))+","+sqlNum(real(f[3].initial))+","+std::to_string(integer(f[4].initial))+","+DB::quote(f[5].initial)+","+DB::quote(f[6].initial)+","+DB::quote(f[7].initial);
 const int stock=integer(f[4].initial);
 const int limited=edit?(f[8].initial=="1"?1:0):(stock>0?1:0);
 bool ok=edit?DB::execute("UPDATE products SET name="+DB::quote(f[0].initial)+",price="+sqlNum(real(f[1].initial))+",wholesale_price="+sqlNum(real(f[2].initial))+",cost_price="+sqlNum(real(f[3].initial))+",stock="+std::to_string(stock)+",stock_limited="+std::to_string(limited)+",category="+DB::quote(f[5].initial)+",barcode="+DB::quote(f[6].initial)+",image_path="+DB::quote(f[7].initial)+",expiry_date="+DB::quote(f[expiryField].initial)+" WHERE id="+value(r,"id")):DB::execute("INSERT INTO products(name,price,wholesale_price,cost_price,stock,category,barcode,image_path,stock_limited,expiry_date) VALUES("+values+","+std::to_string(limited)+","+DB::quote(f[expiryField].initial)+")");
 if(!ok){if(newImage){std::error_code ec;std::filesystem::remove(storedImage,ec);}dbError();return false;}
 refresh();
 Row saved{{"expiry_date",f[expiryField].initial},{"stock_limited",std::to_string(limited)},{"stock",std::to_string(stock)}};
 if(expiryAlert(saved))alert(wide(f[0].initial)+L" — "+expiryStatus(saved)+L"\n"+wide(f[expiryField].initial),MB_OK|MB_ICONWARNING);
 return true;
}
bool addProductToCart(Row r,int qty){
 if(r.empty()){alert(Ui::choose(L"المنتج غير موجود",L"Product not found"));return false;}
 if(qty<1){alert(Ui::choose(L"الكمية غير صحيحة",L"Invalid quantity"));return false;}
 if(number(r,"price")<=0){alert(Ui::choose(L"حدد سعر المنتج قبل إضافته إلى السلة",L"Ask Admin to set a price before adding this product"));return false;}
 int stock=integer(value(r,"stock")),existing=0;
 for(const auto &c:cart)if(value(c,"id")==value(r,"id")){existing=integer(value(c,"qty"));break;}
 if(integer(value(r,"stock_limited"))&&qty+existing>stock){alert(Ui::choose(L"الكمية المطلوبة أكبر من المخزون",L"The requested quantity exceeds available stock"));return false;}
 for(auto &c:cart)if(value(c,"id")==value(r,"id")){c["qty"]=std::to_string(existing+qty);updateCart();return true;}
 r["qty"]=std::to_string(qty);cart.push_back(r);updateCart();return true;
}
void addGalleryProduct(int id){
 if(!sessionActive||page!=0||!IsWindowEnabled(mainWindow))return;
 auto rows=DB::query("SELECT * FROM products WHERE id="+std::to_string(id)+" LIMIT 1");
 if(rows.empty()){alert(Ui::choose(L"هذا المنتج لم يعد متاحاً",L"This product is no longer available"));return;}
 if(addProductToCart(rows.front(),1)&&!isAdmin()&&!cartReview){
  if(HWND hint=GetDlgItem(mainWindow,943)){SetWindowTextW(hint,(Ui::choose(L"تمت الإضافة إلى السلة: ",L"Added to cart: ")+W(rows.front(),"name")).c_str());SetTimer(mainWindow,3,1800,nullptr);}
 }
}
std::string barcodeWhere(const std::string &code){return "barcode="+DB::quote(code);}
void addBarcode(){
 if(!sessionActive||page!=0||cartReview||!barcodeBox||!IsWindowEnabled(mainWindow))return;
 const std::string raw=txt(barcodeBox),code=Barcode::normalize(raw);if(code.empty())return;
 auto found=DB::query("SELECT * FROM products WHERE barcode="+DB::quote(raw)+" OR "+barcodeWhere(code)+" ORDER BY id LIMIT 2");
 if(!DB::error().empty()){dbError();return;}
 if(found.size()>1){alert(Ui::choose(L"هذا الباركود مرتبط بأكثر من منتج. اطلب من Admin إزالة التكرار.",L"This barcode matches multiple products. Ask Admin to remove the duplicate."),MB_OK|MB_ICONWARNING);return;}
 if(found.empty()){
  const std::wstring question=Ui::choose(L"هذا الباركود غير مسجّل: ",L"This barcode is not registered: ")+wide(code)+Ui::choose(L"\nهل تريد إضافة منتج جديد؟",L"\nDo you want to add a new product?");
  if(MessageBoxW(mainWindow,question.c_str(),storeTitle().c_str(),MB_YESNO|MB_ICONQUESTION)==IDYES){
   if(saveProduct(false,code)&&barcodeBox)SetWindowTextW(barcodeBox,L"");
  }else if(barcodeBox)SetWindowTextW(barcodeBox,L"");
  // Saving may rebuild the sale controls. Always use the current barcode handle.
  if(barcodeBox){SendMessageW(barcodeBox,EM_SETSEL,0,-1);SetFocus(barcodeBox);}return;
 }
 if(addProductToCart(found.front(),1)&&barcodeBox){SetWindowTextW(barcodeBox,L"");SetFocus(barcodeBox);}
}
void removeCart(){
 if(cart.empty())return;
 const int i=cartTable?ListView_GetNextItem(cartTable,-1,LVNI_SELECTED):-1;
 if(i<0||i>=(int)cart.size()){alert(Ui::choose(L"حدد منتجاً من السلة لحذفه",L"Select a product in the cart to remove"));return;}
 cart.erase(cart.begin()+i);updateCart();
}
void changeCartQuantity(int delta){
 const int i=cartTable?ListView_GetNextItem(cartTable,-1,LVNI_SELECTED):-1;
 if(i<0||i>=(int)cart.size()){alert(Ui::choose(L"حدد منتجاً من السلة أولاً",L"Select a product in the cart first"));return;}
 if(delta>0){addGalleryProduct(integer(value(cart[i],"id")));return;}
 const int qty=integer(value(cart[i],"qty"));
 if(qty<=1)cart.erase(cart.begin()+i);else cart[i]["qty"]=std::to_string(qty-1);
 updateCart();
}
bool parseQuantity(const std::string &text,int &quantity){
 if(text.empty()||text.size()>6)return false;
 for(char c:text)if(c<'0'||c>'9')return false;
 quantity=integer(text);return quantity>=0&&quantity<=999999;
}
void setCartQuantity(){
 if(!sessionActive||page!=0)return;
 const int index=cartTable?ListView_GetNextItem(cartTable,-1,LVNI_SELECTED):-1;
 if(index<0||index>=(int)cart.size()){alert(Ui::choose(L"حدد منتجاً من السلة أولاً",L"Select a product in the cart first"));return;}
 std::vector<Field> fields={{Ui::choose(L"العدد الجديد (0 لحذف المنتج)",L"New quantity (0 removes the product)"),value(cart[index],"qty")}};
 if(!form(Ui::choose(L"تعديل عدد المنتج",L"Edit product quantity"),fields))return;
 int quantity=0;if(!parseQuantity(fields[0].initial,quantity)){alert(Ui::choose(L"أدخل عدداً صحيحاً من 0 إلى 999999.",L"Enter a whole number from 0 to 999999."),MB_OK|MB_ICONWARNING);return;}
 if(quantity==0){cart.erase(cart.begin()+index);updateCart();return;}
 const auto product=DB::query("SELECT * FROM products WHERE id="+value(cart[index],"id")+" LIMIT 1");
 if(product.empty()){alert(Ui::choose(L"هذا المنتج لم يعد متاحاً",L"This product is no longer available"));return;}
 if(number(product.front(),"stock_limited")!=0&&quantity>number(product.front(),"stock")){alert(Ui::choose(L"الكمية المطلوبة أكبر من المخزون",L"The requested quantity exceeds available stock"));return;}
 cart[index]["qty"]=std::to_string(quantity);updateCart();
}
bool parseMoney(const std::string &text,double &amount){
 try{
  size_t used=0;amount=std::stod(text,&used);
  if(!std::isfinite(amount)||std::abs(amount)>1000000000.0||text.find_first_not_of(" \t\r\n",used)!=std::string::npos)return false;
  amount=std::round(amount*1000.0)/1000.0;return true;
 }catch(...){return false;}
}
void checkout(){
 if(!sessionActive||cart.empty()){alert(Ui::choose(L"السلة فارغة",L"Your cart is empty"));return;}
 if(SHOW_SHIFTS&&isAdmin()&&currentShift<=0){alert(L"اضغط بدء الشيفت وأدخل كلمة مروره قبل الشراء.",MB_OK|MB_ICONWARNING);return;}
 const double total=cartSubtotal();
 const bool admin=isAdmin();
 Coupons::Coupon coupon;
 if(!admin&&!appliedCoupon.code.empty()){
  if(!Coupons::find(appliedCoupon.code,coupon)||!coupon.active){appliedCoupon={};updateCart();alert(Ui::choose(L"كود الخصم لم يعد مفعّلاً. راجع الإجمالي قبل الشراء.",L"The discount code is no longer active. Review the total before buying."),MB_OK|MB_ICONWARNING);return;}
  if(coupon.basisPoints!=appliedCoupon.basisPoints){appliedCoupon=coupon;updateCart();alert(Ui::choose(L"تغيّرت نسبة الخصم. راجع الإجمالي ثم أعد الشراء.",L"The discount percentage changed. Review the total and try again."),MB_OK|MB_ICONWARNING);return;}
 }
 const double codedDiscount=Coupons::discount(total,coupon.basisPoints),paymentTotal=total-codedDiscount;
 std::vector<Field> f=admin?std::vector<Field>{{Ui::choose(L"اسم الزبون (اختياري)",L"Customer name (optional)"),""},{Ui::choose(L"رقم الهاتف (اختياري)",L"Phone number (optional)"),""},{Ui::choose(L"المبلغ المدفوع",L"Amount received"),sqlNum(total)},{Ui::choose(L"خصم على الفاتورة",L"Order discount"),"0"}}:std::vector<Field>{{Ui::choose(L"المبلغ المدفوع",L"Amount received"),sqlNum(paymentTotal)}};
 const int paidField=admin?2:0,discountField=admin?3:-1;int methodIndex=0;
 if(!form(Ui::choose(L"الدفع — ",L"Payment - ")+wide(userName),f,paymentTotal,paidField,discountField,-1,false,&methodIndex))return;
 const std::string method=methodIndex==1?"card":"cash";
 double discount=codedDiscount,received=0;
 if((admin&&!parseMoney(f[3].initial,discount))||!parseMoney(f[paidField].initial,received)||discount<0||discount>total||received<0){alert(Ui::choose(L"أدخل مبالغ صحيحة",L"Enter valid amounts"));return;}
 const double grand=total-discount;
 if(method=="card")received=grand;
 const double change=method=="cash"?std::max(0.0,received-grand):0.0,paid=std::min(received,grand);
 if(paid+0.0001<grand){alert(Ui::choose(L"المبلغ المدفوع أقل من الإجمالي؛ لم يتم حفظ الطلب",L"The amount received is below the total. The order was not saved."));return;}
 const std::string customer=admin?f[0].initial:"",phone=admin?f[1].initial:"";
 if(!DB::execute("BEGIN IMMEDIATE")){dbError();return;}
 if(SHOW_SHIFTS&&admin){
  const auto active=DB::query("SELECT id FROM shifts WHERE id="+std::to_string(currentShift)+" AND user_key="+DB::quote(userKey)+" AND status='open'");
  if(active.empty()){DB::execute("ROLLBACK");alert(L"الشيفت مغلق. سجّل الخروج ثم ادخل مجدداً.",MB_OK|MB_ICONERROR);return;}
 }
 if(!coupon.code.empty()){
  Coupons::Coupon verified;
  if(!Coupons::find(coupon.code,verified)||!verified.active||verified.basisPoints!=coupon.basisPoints){DB::execute("ROLLBACK");updateCart();alert(Ui::choose(L"تغيّر كود الخصم أثناء الدفع؛ لم يتم حفظ الطلب. راجع السلة وأعد المحاولة.",L"The discount code changed during payment. The order was not saved. Review your cart and try again."),MB_OK|MB_ICONWARNING);return;}
 }
 const std::string invoice="INSERT INTO invoices(invoice_no,date,customer,customer_phone,seller_key,seller_name,subtotal,discount_amount,tax,grand_total,pay_method,paid_amount,change_amount,remaining_debt,manual,note) VALUES("+
 DB::quote(nextInvoice("INV"))+","+DB::quote(now())+","+DB::quote(customer)+","+DB::quote(phone)+","+DB::quote(userKey)+","+DB::quote(userName)+","+sqlNum(total)+","+sqlNum(discount)+",0,"+sqlNum(grand)+","+DB::quote(method)+","+sqlNum(paid)+","+sqlNum(change)+","+sqlNum(grand-paid)+",0,'')";
 bool ok=DB::execute(invoice);const long long id=DB::lastId();
 // AUTOINCREMENT gives a durable order identity even if an invoice is later deleted.
 std::ostringstream order;order<<(admin?"A":"U")<<userKey.back()<<"-"<<std::setfill('0')<<std::setw(6)<<id;
 const std::string orderNo=order.str();
 if(ok)ok=DB::execute("UPDATE invoices SET order_no="+DB::quote(orderNo)+",shift_id="+std::to_string(admin?currentShift:0)+",discount_code="+DB::quote(coupon.code)+",discount_percent_bps="+std::to_string(coupon.basisPoints)+" WHERE id="+std::to_string(id));
 for(const auto &r:cart)if(ok){
  const std::string qty=value(r,"qty");
  ok=DB::execute("INSERT INTO invoice_items(invoice_id,product_id,name,price,cost_price,qty) VALUES("+std::to_string(id)+","+value(r,"id")+","+DB::quote(value(r,"name"))+","+sqlNum(number(r,"price"))+","+sqlNum(number(r,"cost_price"))+","+qty+")");
  if(ok&&integer(value(r,"stock_limited"))){
   ok=DB::execute("UPDATE products SET stock=stock-"+qty+" WHERE id="+value(r,"id")+" AND stock >= "+qty);
   if(ok&&DB::changes()!=1)ok=false;
  }
 }
 if(ok)ok=DB::execute("COMMIT");
 if(!ok){const std::wstring error=Ui::choose(L"لم يتم حفظ الطلب؛ تم التراجع عن العملية. ",L"The order was not saved. The transaction was rolled back. ")+wide(DB::error());DB::execute("ROLLBACK");alert(error,MB_OK|MB_ICONERROR);return;}
 autoBackup();cart.clear();appliedCoupon={};if(!isAdmin()){cartReview=false;refresh();}else updateCart();
 std::wstring completed=Ui::choose(L"تم الدفع بنجاح\nرقم الطلب: ",L"Payment successful\nOrder number: ")+wide(orderNo)+Ui::choose(L"\nالحساب: ",L"\nAccount: ")+wide(userName);
 if(change>0.0001)completed+=Ui::choose(L"\nالباقي للزبون: ",L"\nChange: ")+money(change)+Ui::choose(L" د.أ",L" JOD");
 completed+=admin?Ui::choose(L"\n\nهل تريد طباعة الفاتورة أو حفظها PDF؟",L"\n\nPrint the receipt or save it as PDF?"):Ui::choose(L"\n\nهل تريد طباعة الفاتورة؟",L"\n\nPrint the receipt?");
 if(MessageBoxW(mainWindow,completed.c_str(),Ui::choose(L"رقم الطلب — تم الشراء",L"Order completed"),MB_YESNO|MB_ICONQUESTION)==IDYES){
  auto saved=DB::query("SELECT * FROM invoices WHERE id="+std::to_string(id)+" LIMIT 1");if(!saved.empty())printInvoice(saved.front());
 }
}
void manualDebt(){std::vector<Field> f={{L"اسم الزبون",""},{L"رقم الهاتف",""},{Ui::choose(L"المبلغ",L"Amount"),"0"},{L"ملاحظة","ذمة يدوية"}};if(!form(L"إضافة ذمة يدوية",f))return;
 double amount=real(f[2].initial);if(f[0].initial.empty()||f[1].initial.empty()||amount<=0){alert(L"الاسم والهاتف والمبلغ الصحيح مطلوبة");return;}
 bool ok=DB::execute("INSERT INTO invoices(invoice_no,date,customer,customer_phone,subtotal,grand_total,pay_method,paid_amount,remaining_debt,manual,note) VALUES("+DB::quote(nextInvoice("DEBT"))+","+DB::quote(now())+","+DB::quote(f[0].initial)+","+DB::quote(f[1].initial)+","+sqlNum(amount)+","+sqlNum(amount)+",'credit',0,"+sqlNum(amount)+",1,"+DB::quote(f[3].initial)+")");if(!ok)dbError();else autoBackup();refresh();}
void payDebt(){Row r=selectedRow();if(r.empty()){alert(L"اختر ذمة من القائمة");return;}double owed=number(r,"remaining_debt");std::vector<Field> f={{L"مبلغ الدفعة",sqlNum(owed)}};if(!form(L"تسديد ذمة",f))return;double paid=real(f[0].initial);if(paid<=0||paid>owed+0.0001){alert(L"الدفعة يجب أن تكون موجبة وألا تتجاوز الدين");return;}
 bool ok=DB::execute("UPDATE invoices SET paid_amount=paid_amount+"+sqlNum(paid)+",remaining_debt=MAX(0,remaining_debt-"+sqlNum(paid)+") WHERE id="+value(r,"id"));if(!ok)dbError();else autoBackup();refresh();}
void editStore(){
 if(!isAdmin())return;
 std::vector<Field> f={{L"اسم المحل",DB::setting("store_name")},{L"رقم الهاتف",DB::setting("store_phone")},{L"العنوان",DB::setting("store_address")}};
 if(!form(L"بيانات المحل",f))return;
 const auto first=f[0].initial.find_first_not_of(" \t\r\n"),last=f[0].initial.find_last_not_of(" \t\r\n");
 if(first==std::string::npos){alert(L"اكتب اسم المتجر أولاً.",MB_OK|MB_ICONWARNING);return;}
 f[0].initial=f[0].initial.substr(first,last-first+1);
 if(!DB::execute("BEGIN IMMEDIATE")){dbError();return;}
 bool ok=DB::setSetting("store_name",f[0].initial)&&DB::setSetting("store_phone",f[1].initial)&&DB::setSetting("store_address",f[2].initial);
 if(ok)ok=DB::execute("COMMIT");
 if(!ok){DB::execute("ROLLBACK");dbError();return;}
 refresh();
}
void editUser(){
 if(!isAdmin())return;
 std::vector<Field> f={{L"الحساب: Admin1 أو User1 أو User2 أو User3","User1"},{L"الاسم الظاهر",""}};
 if(!form(L"تغيير اسم الحساب",f))return;
 bool valid=false;for(const char *key:ACCOUNT_KEYS)if(f[0].initial==key)valid=true;
 if(!valid){alert(L"اختر Admin1 أو User1 أو User2 أو User3");return;}
 if(f[1].initial.empty()){alert(L"اكتب الاسم الظاهر");return;}
 bool ok=DB::execute("UPDATE users SET display_name="+DB::quote(f[1].initial)+" WHERE key="+DB::quote(f[0].initial));
 if(!ok)dbError();else if(f[0].initial==userKey){userName=f[1].initial;updateWindowTitle();}
 refresh();
}
void printInvoice(){Row selectedInvoice=selectedRow();if(selectedInvoice.empty()){alert(L"اختر فاتورة من الجدول أولاً",MB_OK|MB_ICONWARNING);return;}auto invoiceRows=DB::query("SELECT * FROM invoices WHERE id="+value(selectedInvoice,"id")+" LIMIT 1");if(invoiceRows.empty()){alert(L"تعذر العثور على الفاتورة",MB_OK|MB_ICONERROR);return;}printInvoice(invoiceRows.front());}
struct ReceiptCanvas {
 static constexpr int dpi=200,width=1654,height=2339;
 HDC dc=nullptr;HBITMAP bitmap=nullptr;HGDIOBJ previous=nullptr;void *pixels=nullptr;
 Pdf::Document document;
 ReceiptCanvas()=default;
 ReceiptCanvas(const ReceiptCanvas&)=delete;
 ReceiptCanvas& operator=(const ReceiptCanvas&)=delete;
 ~ReceiptCanvas(){if(previous&&previous!=HGDI_ERROR)SelectObject(dc,previous);if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);}
 bool open(){
  dc=CreateCompatibleDC(nullptr);if(!dc)return false;
  BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=width;
  info.bmiHeader.biHeight=-height;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
  bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);if(!bitmap||!pixels)return false;
  previous=SelectObject(dc,bitmap);return previous&&previous!=HGDI_ERROR;
 }
 bool begin(){return PatBlt(dc,0,0,width,height,WHITENESS)!=FALSE;}
 bool end(){
  if(!GdiFlush())return false;
  try{return document.addBgra(static_cast<const std::uint8_t*>(pixels),width,height);}catch(...){return false;}
 }
};
void printInvoice(const Row &inv){
 const auto items=DB::query("SELECT name,price,qty FROM invoice_items WHERE invoice_id="+value(inv,"id"));
 std::vector<Field> choices;int outputChoice=0;
 if(!form(isAdmin()?Ui::choose(L"الفاتورة — طباعة أو PDF",L"Receipt - Print or PDF"):Ui::choose(L"طباعة الفاتورة",L"Print receipt"),choices,-1,-1,-1,-1,false,nullptr,&outputChoice))return;
 const bool asPDF=isAdmin()&&outputChoice==1;std::wstring pdfPath;HDC dc=nullptr;ReceiptCanvas canvas;
 PRINTDLGW pd{};pd.lStructSize=sizeof(pd);pd.hwndOwner=mainWindow;pd.Flags=PD_RETURNDC|PD_USEDEVMODECOPIESANDCOLLATE|PD_NOPAGENUMS|PD_NOSELECTION;
 if(asPDF){
  std::wstring name=L"Invoice-"+W(inv,"invoice_no").substr(0,120)+L".pdf";for(wchar_t &c:name)if(std::wstring(L"\\/:*?\"<>|").find(c)!=std::wstring::npos)c=L'_';
  std::vector<wchar_t> path(32768,L'\0');std::copy(name.begin(),name.end(),path.begin());
  wchar_t documents[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,documents);
  OPENFILENAMEW save{};save.lStructSize=sizeof(save);save.hwndOwner=mainWindow;save.lpstrFilter=L"PDF (*.pdf)\0*.pdf\0";save.lpstrDefExt=L"pdf";save.lpstrFile=path.data();save.nMaxFile=(DWORD)path.size();save.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;save.lpstrTitle=Ui::choose(L"حفظ الفاتورة PDF",L"Save receipt as PDF");save.lpstrInitialDir=documents[0]?documents:nullptr;
  if(!GetSaveFileNameW(&save)){if(CommDlgExtendedError())alert(Ui::choose(L"تعذر اختيار مسار حفظ PDF. رمز الخطأ: ",L"Unable to select a PDF save location. Error: ")+std::to_wstring(CommDlgExtendedError()),MB_OK|MB_ICONERROR);return;}
  pdfPath=path.data();
  if(!canvas.open()){alert(Ui::choose(L"تعذر تجهيز صفحات PDF. أغلق بعض البرامج وأعد المحاولة.",L"Unable to prepare PDF pages. Close some applications and try again."),MB_OK|MB_ICONERROR);return;}
  dc=canvas.dc;
 }else{
  if(!PrintDlgW(&pd)){if(CommDlgExtendedError()!=0)alert(Ui::choose(L"تعذر فتح نافذة الطباعة",L"Unable to open the print dialog"),MB_OK|MB_ICONERROR);if(pd.hDevMode)GlobalFree(pd.hDevMode);if(pd.hDevNames)GlobalFree(pd.hDevNames);return;}
  dc=pd.hDC;
 }
 DOCINFOW doc{};doc.cbSize=sizeof(doc);const std::wstring documentTitle=storeTitle()+L" - Invoice";doc.lpszDocName=documentTitle.c_str();doc.lpszOutput=nullptr;
 if(!asPDF&&(!dc||StartDocW(dc,&doc)<=0)){if(dc)DeleteDC(dc);if(pd.hDevMode)GlobalFree(pd.hDevMode);if(pd.hDevNames)GlobalFree(pd.hDevNames);alert(Ui::choose(L"تعذر بدء الطباعة. تحقق من الطابعة.",L"Unable to start printing. Check the printer."),MB_OK|MB_ICONERROR);return;}
 const int dpi=asPDF?ReceiptCanvas::dpi:std::max(96,GetDeviceCaps(dc,LOGPIXELSY));const int pageWidth=asPDF?ReceiptCanvas::width:GetDeviceCaps(dc,HORZRES),pageHeight=asPDF?ReceiptCanvas::height:GetDeviceCaps(dc,VERTRES);
 const int margin=pageWidth/12,right=pageWidth-margin,bottom=pageHeight-margin;
 HFONT body=CreateFontW(-MulDiv(11,dpi,72),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 HFONT heading=CreateFontW(-MulDiv(18,dpi,72),0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 HFONT emphasized=CreateFontW(-MulDiv(12,dpi,72),0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 HFONT old=(HFONT)SelectObject(dc,body);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(20,20,20));
 auto beginPage=[&](){return asPDF?canvas.begin():StartPage(dc)>0;};
 auto endPage=[&](){return asPDF?canvas.end():EndPage(dc)>0;};
 bool pageStarted=beginPage(),printFailed=!pageStarted||!body||!heading||!emphasized;int y=margin;
 auto line=[&](const std::wstring &text,HFONT useFont,bool centered=false){
  const int textHeight=MulDiv(useFont==heading?26:18,dpi,72),rowHeight=textHeight+MulDiv(3,dpi,72);
  if(printFailed)return;
  if(y+rowHeight>bottom){if(!endPage())printFailed=true;pageStarted=beginPage();if(!pageStarted)printFailed=true;y=margin;}
  if(!pageStarted||printFailed)return;SelectObject(dc,useFont);RECT r{margin,y,right,y+textHeight};
  if(!text.empty()&&!DrawTextW(dc,text.c_str(),-1,&r,(centered?DT_CENTER:(Ui::english?DT_LEFT:DT_RIGHT))|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|(Ui::english?0:DT_RTLREADING)))printFailed=true;y+=rowHeight;
 };
 const std::wstring storeName=storeTitle();
 const std::string storePhone=DB::setting("store_phone");
 const std::string storeAddress=DB::setting("store_address");
 line(storeName,heading,true);
 if(!storeAddress.empty())line(wide(storeAddress),body,true);
 if(!storePhone.empty())line(Ui::choose(L"هاتف المحل: ",L"Store phone: ")+wide(storePhone),body,true);
 line(Ui::choose(L"فاتورة بيع",L"Sales receipt"),emphasized,true);
 const std::wstring orderNo=value(inv,"order_no").empty()?W(inv,"invoice_no"):W(inv,"order_no");
 line(Ui::choose(L"رقم الطلب: ",L"Order number: ")+orderNo,heading,true);
 line(Ui::choose(L"رقم الفاتورة: ",L"Receipt number: ")+W(inv,"invoice_no"),body);
 line(Ui::choose(L"الحساب: ",L"Account: ")+W(inv,"seller_name")+L" ("+W(inv,"seller_key")+L")",body);
 if(SHOW_SHIFTS&&isAdmin())line(L"الشيفت: "+W(inv,"shift_id"),body);if(value(inv,"sale_status")=="void")line(Ui::choose(L"فاتورة ملغاة",L"Voided receipt"),emphasized,true);
 line(Ui::choose(L"التاريخ: ",L"Date: ")+W(inv,"date"),body);line(Ui::choose(L"الزبون: ",L"Customer: ")+W(inv,"customer"),body);line(Ui::choose(L"الهاتف: ",L"Phone: ")+W(inv,"customer_phone"),body);
 line(L"----------------------------------------",body,true);line(Ui::choose(L"المنتجات",L"Products"),emphasized);
 for(const Row &item:items){std::wstring itemLine=W(item,"name")+L"  |  "+W(item,"qty")+L" × "+money(number(item,"price"))+L" = "+money(number(item,"qty")*number(item,"price"))+Ui::choose(L" د.أ",L" JOD");line(itemLine,body);}
 line(L"----------------------------------------",body,true);
 if(number(inv,"discount_amount")>0||!value(inv,"discount_code").empty()){
  line(Ui::choose(L"قبل الخصم: ",L"Subtotal: ")+money(number(inv,"subtotal"))+Ui::choose(L" د.أ",L" JOD"),body);
  if(!value(inv,"discount_code").empty())line(Ui::choose(L"كود الخصم: ",L"Discount code: ")+W(inv,"discount_code")+L" ("+wide(Coupons::percent(static_cast<int>(number(inv,"discount_percent_bps"))))+L"%)",body);
  line(Ui::choose(L"الخصم: ",L"Discount: ")+money(number(inv,"discount_amount"))+Ui::choose(L" د.أ",L" JOD"),body);
 }
 line(Ui::choose(L"الإجمالي: ",L"Total: ")+money(number(inv,"grand_total"))+Ui::choose(L" د.أ",L" JOD"),emphasized);
 line(Ui::choose(L"المستلم: ",L"Amount received: ")+money(number(inv,"paid_amount")+number(inv,"change_amount"))+Ui::choose(L" د.أ",L" JOD"),body);
 if(number(inv,"change_amount")>0.0001)line(Ui::choose(L"الباقي للزبون: ",L"Change: ")+money(number(inv,"change_amount"))+Ui::choose(L" د.أ",L" JOD"),body);
 if(number(inv,"remaining_debt")>0.001)line(Ui::choose(L"المتبقي كذمة: ",L"Outstanding debt: ")+money(number(inv,"remaining_debt"))+Ui::choose(L" د.أ",L" JOD"),body);
 line(Ui::choose(L"طريقة الدفع: ",L"Payment method: ")+paymentName(inv),body);line(Ui::choose(L"شكراً لزيارتكم",L"Thank you for shopping with us"),emphasized,true);
 SelectObject(dc,old);if(pageStarted&&!printFailed&&!endPage())printFailed=true;
 int result=-1;std::string pdfError;
 if(asPDF){if(!printFailed&&canvas.document.save(std::filesystem::path(pdfPath),pdfError))result=1;}
 else{if(printFailed)AbortDoc(dc);else result=EndDoc(dc);DeleteDC(dc);}
 GlobalFree(pd.hDevMode);GlobalFree(pd.hDevNames);DeleteObject(body);DeleteObject(heading);DeleteObject(emphasized);
 if(result<=0)alert(asPDF?Ui::choose(L"تعذر حفظ PDF. اختر مجلداً قابلاً للكتابة، وأغلق الملف إن كان مفتوحاً، ثم أعد المحاولة.\n",L"Unable to save PDF. Choose a writable folder, close the file if open, and try again.\n")+pdfPath+L"\n"+wide(pdfError):Ui::choose(L"لم تكتمل طباعة الفاتورة",L"Printing did not complete"),MB_OK|MB_ICONERROR);
 else alert(asPDF?Ui::choose(L"تم حفظ الفاتورة PDF بنجاح في:\n",L"Receipt PDF saved successfully to:\n")+pdfPath:Ui::choose(L"تم إرسال الفاتورة إلى الطابعة",L"Receipt sent to the printer"));
}
std::wstring shiftSummary(const Row &row,const Reports::Stats &st){
 return Ui::choose(L"الشيفت: ",L"Shift: ")+W(row,"id")+L"  |  الحساب: "+W(row,"user_name")+
 L"\nالبداية: "+W(row,"opened_at")+L"\nالنهاية: "+(value(row,"closed_at").empty()?L"مفتوح حتى الآن":W(row,"closed_at"))+
 L"\n\nالطلبات المكتملة: "+std::to_wstring(st.orders)+L"  |  القطع: "+std::to_wstring(st.units)+
 L"\nالمبيعات بعد الخصم: "+money(st.sales)+L" د.أ\nنقد المبيعات: "+money(st.cash)+L" د.أ\nالبطاقة: "+money(st.card)+
 L" د.أ\nالخصومات: "+money(st.discount)+L" د.أ\nتكلفة المنتجات المباعة: "+money(st.cost)+L" د.أ\nالربح الإجمالي: "+money(st.profit)+
 L" د.أ\nهامش الربح: "+money(st.margin)+L" %\nحصة الشيفت من مبيعات اليوم: "+money(st.share)+L" %\nالعمليات الملغاة: "+std::to_wstring(st.voids)+
 L"\nمتوسط الطلب: "+money(st.orders?st.sales/st.orders:0)+L" د.أ\n\nالربح إجمالي قبل المصروفات ويعتمد على تكلفة المنتجات.";
}
void login(){
 if(sessionActive)return;
 std::vector<Field> credentials;
 if(!form(Ui::choose(L"اختر الحساب لتسجيل الدخول",L"Select an account to sign in"),credentials,-1,-1,-1,-1,true))return;
 cart.clear();appliedCoupon={};cartReview=false;productFilter.clear();selectedCategory.clear();page=isAdmin()?5:0;
 updateWindowTitle();refresh();
 if(isAdmin()&&!Auth::configured()){configureLogoutPassword();if(!Auth::configured()){page=4;refresh();}}
 if(SHOW_SHIFTS&&isAdmin()&&!Auth::shiftConfigured()){page=4;refresh();alert(L"حدد كلمة مرور بدء الشيفت من زر كلمة مرور الشيفت في الإعدادات.");}
 notifyExpiry();
}
bool logout(bool exiting){
 if(!sessionActive)return true;
 Row row;Reports::Stats st;const bool hasShift=isAdmin()&&currentShift>0;
 if(hasShift){
 const auto shifts=DB::query("SELECT * FROM shifts WHERE id="+std::to_string(currentShift)+" AND user_key="+DB::quote(userKey));
 if(shifts.empty()){alert(Ui::choose(L"تعذر قراءة جلسة البيع. لم يتم تسجيل الخروج.",L"Unable to read the sales session. You are still signed in."),MB_OK|MB_ICONERROR);return false;}row=shifts.front();
 if(isAdmin()){
  if(value(row,"status")=="open"){if(!Reports::shiftStats(currentShift,now().substr(0,10),st)){dbError();return false;}}
  else if(!Reports::loadShift(currentShift,row,st)){dbError();return false;}
 }
 }
 std::wstring message=isAdmin()&&hasShift?shiftSummary(row,st):Ui::choose(L"سيتم تسجيل الخروج من الحساب.",L"You will be signed out.");
 if(!cart.empty())message+=Ui::choose(L"\n\nتوجد منتجات غير مدفوعة في السلة؛ سيؤدي الخروج إلى مسحها.",L"\n\nYour cart contains unpaid products. Signing out will clear it.");
 message+=exiting?Ui::choose(L"\n\nهل تريد إنهاء البرنامج؟",L"\n\nExit the application?"):Ui::choose(L"\n\nهل تريد تسجيل الخروج؟",L"\n\nSign out?");
 if(MessageBoxW(mainWindow,message.c_str(),isAdmin()&&hasShift?L"ملخص الشيفت — تسجيل الخروج":Ui::choose(L"تسجيل الخروج",L"Sign out"),MB_YESNO|MB_ICONQUESTION)!=IDYES)return false;
 if(hasShift&&value(row,"status")=="open"){
  std::string error;if(!Reports::closeShift(currentShift,userKey,now(),st,error)){alert(isAdmin()?L"تعذر إغلاق الشيفت: "+wide(error):Ui::choose(L"تعذر إنهاء جلسة البيع؛ بقي البرنامج مفتوحاً. راجع Admin.",L"Unable to end the sales session. The application remains open. Contact Admin."),MB_OK|MB_ICONERROR);return false;}autoBackup();
 }
 cart.clear();appliedCoupon={};cartReview=false;currentShift=0;sessionActive=false;userKey.clear();userName.clear();userRole.clear();productFilter.clear();selectedCategory.clear();page=0;
 updateWindowTitle();refresh();
 if(!exiting)login();
 return true;
}
void showShift(){
 if(!isAdmin())return;const Row selected=selectedRow();if(selected.empty()){alert(L"اختر شيفتاً من الجدول");return;}
 Row row;Reports::Stats st;const long long id=std::stoll(value(selected,"id"));
 if(!Reports::loadShift(id,row,st)){dbError();return;}
 if(value(row,"status")=="open")Reports::shiftStats(id,now().substr(0,10),st);
 alert(shiftSummary(row,st));
}
void drawCategory(const DRAWITEMSTRUCT *d){
 if(d->itemID==(UINT)-1||d->itemID>=categoryNames.size())return;
 const bool active=(d->itemState&ODS_SELECTED)!=0;RECT r=d->rcItem;InflateRect(&r,-3,-3);
 panel(d->hDC,r,active?RGB(22,70,64):RGB(24,24,24));
 paintText(d->hDC,categoryNames[d->itemID],r,font,active?RGB(94,234,212):RGB(226,232,240),DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_RTLREADING);
}
void autoBackup(){
 const auto file=std::filesystem::path(DB::backupDirectory())/(L"Sales-Auto-"+wide(now().substr(0,10))+L".sqlite3");
 std::wstring error;if(!DB::backup(file.wstring(),error))alert(Ui::choose(L"تم حفظ العملية في النظام، لكن تعذر تحديث النسخة الاحتياطية:\n",L"The transaction is saved, but the backup could not be updated:\n")+error,MB_OK|MB_ICONWARNING);
}
void saveBackup(){
 if(!isAdmin())return;
 const auto directory=DB::backupDirectory();
 try{std::filesystem::create_directories(directory);}catch(...){alert(L"تعذر فتح مجلد النسخ الاحتياطية. تحقق من صلاحيات المستندات.",MB_OK|MB_ICONERROR);return;}
 std::wstring name=L"Sales-"+wide(now())+L".sqlite3";for(auto &c:name)if(c==L':')c=L'-';
 std::vector<wchar_t> path(32768,L'\0');std::copy(name.begin(),name.end(),path.begin());
 OPENFILENAMEW save{};save.lStructSize=sizeof(save);save.hwndOwner=mainWindow;save.lpstrFilter=L"SQLite backup (*.sqlite3)\0*.sqlite3\0";save.lpstrDefExt=L"sqlite3";save.lpstrFile=path.data();save.nMaxFile=(DWORD)path.size();save.lpstrInitialDir=directory.c_str();save.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;save.lpstrTitle=L"حفظ نسخة المبيعات";
 if(!GetSaveFileNameW(&save)){if(CommDlgExtendedError())alert(L"تعذر فتح نافذة حفظ النسخة.",MB_OK|MB_ICONERROR);return;}
 std::wstring error;if(!DB::backup(path.data(),error)){alert(error,MB_OK|MB_ICONERROR);return;}
 auto csv=std::filesystem::path(path.data());csv.replace_extension(L".csv");
 std::wstring csvError;
 if(!DB::exportSalesCsv(csv.wstring(),csvError)){
  alert(L"حُفظت نسخة الاسترجاع SQLite، لكن تعذر إنشاء CSV للقراءة:\n"+csvError+L"\n\nالنسخة الكاملة:\n"+std::wstring(path.data()),MB_OK|MB_ICONWARNING);return;
 }
 alert(L"تم حفظ ملفين بجانب بعضهما:\n\nنسخة الاسترجاع الكاملة (.sqlite3):\n"+std::wstring(path.data())+L"\n\nملف المبيعات الذي يفتح في Excel (.csv):\n"+csv.wstring()+L"\n\nالصور المحفوظة في مجلد SystemOfSelling_Images بجانبهما. للاسترجاع اختر ملف .sqlite3 من الإعدادات.");
}
void restoreBackup(){
 if(!isAdmin())return;
 if(!Auth::invoiceConfigured()){alert(L"حدد كلمة مرور حذف الفاتورة من إعدادات Admin أولاً لحماية الاسترجاع.",MB_OK|MB_ICONWARNING);return;}
 std::vector<Field> fields={{L"كلمة مرور حذف الفاتورة","",true}};
 if(!form(L"تأكيد استرجاع النسخة — Admin",fields)){clearSecrets(fields);return;}
 const bool authorized=Auth::verifyInvoicePassword(fields[0].initial);clearSecrets(fields);
 if(!authorized){alert(L"كلمة المرور غير صحيحة. لم تتغير البيانات.",MB_OK|MB_ICONERROR);return;}
 std::vector<wchar_t> selected(32768,L'\0');
 const auto directory=DB::backupDirectory();
 OPENFILENAMEW picker{};picker.lStructSize=sizeof(picker);picker.hwndOwner=mainWindow;picker.lpstrFilter=L"نسخة System of Selling (*.sqlite3)\0*.sqlite3\0";picker.lpstrFile=selected.data();picker.nMaxFile=(DWORD)selected.size();picker.lpstrInitialDir=directory.c_str();picker.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;picker.lpstrTitle=L"اختر ملف الاسترجاع SQLite";
 if(!GetOpenFileNameW(&picker)){if(CommDlgExtendedError())alert(L"تعذر فتح نافذة اختيار النسخة.",MB_OK|MB_ICONERROR);return;}
 if(MessageBoxW(mainWindow,L"سيُستبدل محتوى قاعدة البيانات الحالي ببيانات النسخة المختارة، بما في ذلك الحسابات والإعدادات وكلمات المرور. سيُحفظ الوضع الحالي تلقائيًا في نسخة أمان قبل الاسترجاع. أغلق أي نسخة أخرى من البرنامج. هل تريد المتابعة؟",L"تأكيد استرجاع النسخة",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;
 std::wstring safety,error;
 if(!DB::restore(selected.data(),safety,error)){alert(error,MB_OK|MB_ICONERROR);return;}
 cart.clear();appliedCoupon={};cartReview=false;currentShift=0;productFilter.clear();selectedCategory.clear();page=4;
 auto account=DB::query("SELECT display_name FROM users WHERE key='Admin1' LIMIT 1");if(!account.empty())userName=value(account.front(),"display_name");
 refresh();
 alert(L"تم استرجاع بيانات النسخة المختارة. نسخة الأمان السابقة محفوظة في:\n"+safety+(error.empty()?L"":L"\n\n"+error));
}
void removeInvoice(){
 if(!isAdmin())return;
 const Row row=selectedRow();if(row.empty()){alert(L"اختر فاتورة من الجدول أولاً",MB_OK|MB_ICONWARNING);return;}
 if(!Auth::invoiceConfigured()){alert(L"حدد كلمة مرور حذف الفاتورة من إعدادات Admin أولاً.",MB_OK|MB_ICONWARNING);return;}
 std::vector<Field> fields={{L"كلمة مرور حذف الفاتورة","",true}};
 if(!form(L"تأكيد كلمة مرور حذف الفاتورة",fields)){clearSecrets(fields);return;}
 const bool correct=Auth::verifyInvoicePassword(fields[0].initial);clearSecrets(fields);
 if(!correct){alert(L"كلمة مرور حذف الفاتورة غير صحيحة؛ لم تتغير الفاتورة.",MB_OK|MB_ICONERROR);return;}
 if(MessageBoxW(mainWindow,L"حذف الفاتورة سيعيد المخزون ويحفظ سجلها كملغاة. متابعة؟",L"حذف الفاتورة",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;
 std::string error;if(!Reports::voidSale(std::stoll(value(row,"id")),error)){alert(L"تعذر حذف الفاتورة: "+wide(error),MB_OK|MB_ICONERROR);return;}autoBackup();refresh();
}
void freshStart(){
 if(!isAdmin())return;
 if(!Auth::invoiceConfigured()){alert(L"حدد كلمة مرور حذف الفاتورة من إعدادات Admin أولاً لحماية عملية البداية الجديدة.",MB_OK|MB_ICONWARNING);return;}
 std::vector<Field> fields={{L"كلمة مرور حذف الفاتورة","",true}};
 if(!form(L"تأكيد البداية الجديدة — Admin",fields)){clearSecrets(fields);return;}
 const bool authorized=Auth::verifyInvoicePassword(fields[0].initial);clearSecrets(fields);
 if(!authorized){alert(L"كلمة المرور غير صحيحة. لم تُمسح أي بيانات.",MB_OK|MB_ICONERROR);return;}
 const auto counts=DB::query("SELECT (SELECT COUNT(*) FROM products) products,(SELECT COUNT(*) FROM invoices) invoices,(SELECT COUNT(*) FROM shifts) shifts");
 if(counts.empty()){dbError();return;}
 const auto &r=counts.front();
 const std::wstring message=L"سيتم حذف جميع المنتجات والفواتير والذمم وعناصرها وبدء ترقيم جديد.\n\nالمنتجات: "+W(r,"products")+L"\nالفواتير والذمم: "+W(r,"invoices")+L"\n\nستبقى الحسابات وكلمات المرور والإعدادات وأكواد الخصم. تُحفظ نسخة احتياطية قبل المسح، ولن يبدأ إن فشل النسخ.\n\nهل تريد تنفيذ البداية الجديدة؟";
 if(MessageBoxW(mainWindow,message.c_str(),L"بداية جديدة — مسح البيانات",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;
 std::wstring backup;std::string error;
 if(!Maintenance::freshStart(isAdmin(),backup,error)){alert(wide(error)+(backup.empty()?L"":L"\n\nالنسخة الاحتياطية محفوظة في:\n"+backup),MB_OK|MB_ICONERROR);return;}
 cart.clear();appliedCoupon={};cartReview=false;currentShift=0;productFilter.clear();selectedCategory.clear();page=4;refresh();
 alert(L"اكتملت البداية الجديدة. المنتجات والمبيعات أصبحت فارغة.\n\nالنسخة الاحتياطية السابقة للمسح:\n"+backup);
}
void editStockThreshold(){
 if(!isAdmin())return;
 std::vector<Field> fields={{L"التنبيه عند وصول المخزون إلى هذا العدد أو أقل",std::to_string(stockThreshold())}};
 if(!form(L"حد تنبيه المستودعات",fields))return;
 int threshold=0;if(!parseQuantity(fields[0].initial,threshold)){alert(L"أدخل عدداً صحيحاً من 0 إلى 999999.",MB_OK|MB_ICONWARNING);return;}
 if(!DB::setSetting("low_stock_threshold",std::to_string(threshold))){dbError();return;}refresh();
}
void command(int id){
 if(!IsWindowEnabled(mainWindow))return;
 if(id==ACT_EXIT_APP){SendMessageW(mainWindow,WM_CLOSE,0,0);return;}
 if(!sessionActive){if(id==ACT_LOGIN)login();return;}
 if(id==ACT_SWITCH_USER){logout(false);return;}
 if(id==ACT_START_SHIFT){if(isAdmin())startShift();return;}
 if(id==ACT_LANGUAGE&&!isAdmin()){Ui::english=!Ui::english;refresh();return;}
 if(id>=NAV_SALE&&id<=NAV_FORECAST){if(!isAdmin()&&id!=NAV_SALE)return;page=id-NAV_SALE;if(id==NAV_FORECAST)forecastDemo=false;refresh();return;}
 if(page==0){
  if(id==ACT_VIEW_CART&&!isAdmin()){cartReview=true;refresh();return;}
  if(id==ACT_BACK_PRODUCTS&&!isAdmin()){cartReview=false;refresh();return;}
  if(id==ACT_SET_QUANTITY){setCartQuantity();return;}
  if(id==ACT_COUPON){applyCoupon();return;}
  if(id==ACT_CLEAR_COUPON){appliedCoupon={};updateCart();return;}
  if(id==ACT_REMOVE_CART)removeCart();else if(id==ACT_CHECKOUT)checkout();else if(id==ACT_INCREASE)changeCartQuantity(1);else if(id==ACT_DECREASE)changeCartQuantity(-1);else if(id==ACT_REFRESH){productFilter=txt(searchBox);filterProducts();SetFocus(searchBox);}
  return;
 }
 if(!isAdmin())return;
 if(id==ACT_BACKUP){saveBackup();return;}
 if(id==ACT_RESTORE){restoreBackup();return;}
 if(id==ACT_REFRESH){if(page==9)forecastDemo=false;refresh();return;}
 if(page==9&&id==ACT_DEMO_FORECAST){forecastDemo=true;refresh();return;}
 if(page==1){
  if(id==ACT_ADD)saveProduct(false);else if(id==ACT_EDIT)saveProduct(true);
  else if(id==ACT_DELETE){Row r=selectedRow();if(!r.empty()&&MessageBoxW(mainWindow,L"هل تريد حذف المنتج؟",L"تأكيد",MB_YESNO|MB_ICONQUESTION)==IDYES){if(!DB::execute("DELETE FROM products WHERE id="+value(r,"id")))dbError();refresh();}}
 }else if(page==2){
  if(id==ACT_PRINT)printInvoice();
  else if(id==ACT_DELETE)removeInvoice();
 }else if(page==3){if(id==ACT_ADD)manualDebt();else if(id==ACT_PAY)payDebt();}
 else if(page==4){if(id==ACT_EDIT)editStore();else if(id==ACT_ADD)editUser();else if(id==ACT_LOGOUT_PASSWORD)configureLogoutPassword();else if(id==ACT_SHIFT_PASSWORD)configureShiftPassword();else if(id==ACT_INVOICE_PASSWORD)configureInvoicePassword();else if(id==ACT_FRESH_START)freshStart();}
 else if(page==6&&id==ACT_SHIFT_DETAILS)showShift();
 else if(page==7&&id==ACT_STOCK_THRESHOLD)editStockThreshold();
 else if(page==8){if(id==ACT_ADD)editCoupon(false);else if(id==ACT_EDIT)editCoupon(true);else if(id==ACT_DELETE)deleteCoupon();else if(id==ACT_COUPON_TOGGLE)toggleCoupon();}
}
LRESULT CALLBACK mainProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
 switch(msg){
 case WM_CREATE:mainWindow=h;refresh();return 0;
 case ADD_PRODUCT_MESSAGE:addGalleryProduct((int)wp);return 0;
 case SCAN_BARCODE_MESSAGE:addBarcode();return 0;
 case WM_PAINT:drawHeader(h);return 0;
 case WM_ERASEBKGND:{RECT r{};GetClientRect(h,&r);FillRect((HDC)wp,&r,backgroundBrush);return 1;}
 case WM_DRAWITEM:{auto *d=(const DRAWITEMSTRUCT*)lp;if(d->CtlID==ACT_CATEGORY_LIST)drawCategory(d);else drawButton(d);return TRUE;}
 case WM_MEASUREITEM:{auto *m=(MEASUREITEMSTRUCT*)lp;if(m->CtlID==ACT_CATEGORY_LIST){m->itemHeight=54;return TRUE;}break;}
 case WM_CTLCOLORSTATIC:{
  HDC dc=(HDC)wp;HWND child=(HWND)lp;SetBkMode(dc,TRANSPARENT);
  if(GetDlgCtrlID(child)==901){SetTextColor(dc,RGB(94,234,212));SelectObject(dc,titleFont);}else if(GetDlgCtrlID(child)==947)SetTextColor(dc,warehouseAlertCount()>0?RGB(248,113,113):RGB(94,234,212));else if(GetDlgCtrlID(child)==953)SetTextColor(dc,forecastDemo?RGB(251,191,36):RGB(241,245,249));else SetTextColor(dc,RGB(241,245,249));
  return (LRESULT)backgroundBrush;
 }
 case WM_CTLCOLORLISTBOX:
 case WM_CTLCOLOREDIT:{HDC dc=(HDC)wp;SetTextColor(dc,RGB(241,245,249));SetBkColor(dc,RGB(24,24,24));SetDCBrushColor(dc,RGB(24,24,24));return (LRESULT)GetStockObject(DC_BRUSH);}
 case WM_NOTIFY:{
  auto *hdr=(NMHDR*)lp;
  if((hdr->hwndFrom==table||hdr->hwndFrom==cartTable)&&hdr->code==NM_CUSTOMDRAW){
   auto *cd=(NMLVCUSTOMDRAW*)lp;
   if(cd->nmcd.dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW;
   if(cd->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){
    const bool selected=(cd->nmcd.uItemState&CDIS_SELECTED)!=0;
    const size_t index=static_cast<size_t>(cd->nmcd.dwItemSpec);
    const bool alertStock=isAdmin()&&page==7&&hdr->hwndFrom==table&&index<current.size()&&number(current[index],"stock_limited")!=0&&number(current[index],"stock")<=stockThreshold();
    const bool alertRow=alertStock||(isAdmin()&&page==7&&hdr->hwndFrom==table&&index<current.size()&&expiryAlert(current[index]));
    cd->clrText=alertRow?RGB(248,113,113):RGB(241,245,249);
    cd->clrTextBk=selected?(alertRow?RGB(90,25,29):RGB(22,70,64)):(alertRow?RGB(48,18,22):(index%2?RGB(32,32,32):RGB(24,24,24)));
    return CDRF_NEWFONT;
   }
  }return 0;
 }
 case WM_COMMAND:{
  const int id=LOWORD(wp),event=HIWORD(wp);
  if(sessionActive&&page==0&&id==ACT_SEARCH&&event==EN_CHANGE&&galleryWindow){productFilter=txt(searchBox);SetTimer(h,2,180,nullptr);return 0;}
  if(sessionActive&&page==0&&((id==ACT_CATEGORIES&&event==CBN_SELCHANGE)||(id==ACT_CATEGORY_LIST&&event==LBN_SELCHANGE))){
   const int i=(int)SendMessageW(id==ACT_CATEGORIES?categoryBox:categoryList,id==ACT_CATEGORIES?CB_GETCURSEL:LB_GETCURSEL,0,0);
   selectedCategory=i>0&&(size_t)i<categoryNames.size()?utf8(categoryNames[i]):"";PostMessageW(h,FILTER_PRODUCTS_MESSAGE,0,0);return 0;
  }
  command(id);return 0;
 }
 case FILTER_PRODUCTS_MESSAGE:if(sessionActive&&page==0&&galleryWindow)filterProducts();return 0;
 case WM_TIMER:if(wp==3){KillTimer(h,3);if(HWND hint=GetDlgItem(h,943))SetWindowTextW(hint,Ui::choose(L"اختر منتجاتك ثم ادفع",L"Pick items, then pay"));return 0;}if(wp==2){KillTimer(h,2);if(sessionActive&&page==0&&galleryWindow)filterProducts();return 0;}if(wp==1&&sessionActive&&isAdmin()&&page==5&&IsWindowEnabled(h))refresh();return 0;
 case WM_CLOSE:if(logout(true))DestroyWindow(h);return 0;
 case WM_GETMINMAXINFO:{auto *limits=(MINMAXINFO*)lp;limits->ptMinTrackSize.x=1100;limits->ptMinTrackSize.y=740;return 0;}
 case WM_SIZE:{
  if(wp==SIZE_MINIMIZED)return 0;
  if(!isAdmin()&&cartReview&&cartTable)layoutCartReview();else if(galleryWindow)layoutSale();else if(table){if(page==5)layoutDashboardTable();else MoveWindow(table,204,206,std::max(700,(int)LOWORD(lp)-224),std::max(220,(int)HIWORD(lp)-226),TRUE);}
  HWND button=GetDlgItem(h,ACT_SWITCH_USER);if(button)MoveWindow(button,(int)LOWORD(lp)-356,14,164,42,TRUE);
  HWND exit=GetDlgItem(h,ACT_EXIT_APP);if(exit)MoveWindow(exit,(int)LOWORD(lp)-180,14,160,42,TRUE);
  HWND language=GetDlgItem(h,ACT_LANGUAGE);if(language)MoveWindow(language,(int)LOWORD(lp)-496,14,128,42,TRUE);
  InvalidateRect(h,nullptr,TRUE);return 0;
 }
 case WM_DESTROY:clearPage();PostQuitMessage(0);return 0;
 }
 return DefWindowProcW(h,msg,wp,lp);
}
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,LPWSTR,int show){
 instance=h;Gdiplus::GdiplusStartupInput gdiplusInput;if(Gdiplus::GdiplusStartup(&gdiplusToken,&gdiplusInput,nullptr)!=Gdiplus::Ok){MessageBoxW(nullptr,L"تعذر تشغيل مكوّن عرض الصور في Windows.",L"System of Selling",MB_ICONERROR);return 1;}INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES|ICC_DATE_CLASSES};InitCommonControlsEx(&ic);
 font=CreateFontW(-18,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 titleFont=CreateFontW(-29,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 buttonFont=CreateFontW(-20,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 backgroundBrush=CreateSolidBrush(RGB(0,0,0));
 std::wstring err;if(!DB::open(err)){MessageBoxW(nullptr,err.c_str(),L"System of Selling - Database error",MB_ICONERROR);DeleteObject(font);DeleteObject(titleFont);DeleteObject(buttonFont);DeleteObject(backgroundBrush);Gdiplus::GdiplusShutdown(gdiplusToken);return 1;}
 // Login dialog uses same native form as all other windows.
 WNDCLASSW fc{};fc.lpfnWndProc=formProc;fc.hInstance=h;fc.hCursor=LoadCursor(nullptr,IDC_ARROW);fc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);fc.lpszClassName=FORM;RegisterClassW(&fc);
 WNDCLASSW wc{};wc.lpfnWndProc=mainProc;wc.hInstance=h;wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=backgroundBrush;wc.lpszClassName=APP;RegisterClassW(&wc);
 WNDCLASSW gc{};gc.lpfnWndProc=galleryProc;gc.hInstance=h;gc.hCursor=LoadCursor(nullptr,IDC_HAND);gc.hbrBackground=backgroundBrush;gc.lpszClassName=GALLERY;RegisterClassW(&gc);
 // Show the owner so its owned login dialog is visible on Windows.
 mainWindow=CreateWindowExW(0,APP,storeTitle().c_str(),WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1130,740,nullptr,nullptr,h,nullptr);
 ShowWindow(mainWindow,show==SW_SHOWMINIMIZED?show:SW_SHOWMAXIMIZED);UpdateWindow(mainWindow);
 SetTimer(mainWindow,1,30000,nullptr);login();
 MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}
 DB::close();DeleteObject(font);DeleteObject(titleFont);DeleteObject(buttonFont);DeleteObject(backgroundBrush);Gdiplus::GdiplusShutdown(gdiplusToken);return (int)m.wParam;
}
