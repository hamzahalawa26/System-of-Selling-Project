#include "forecast.h"
#include "db.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>

namespace Forecast {
namespace {
constexpr int dimensions=8;
using Features=std::array<double,dimensions>;
bool leap(int year){return year%4==0&&(year%100!=0||year%400==0);}
int yearStart(int year){
 const int before=year-1;
 return 365*(year-1970)+(before/4-before/100+before/400)-(1969/4-1969/100+1969/400);
}
bool parseDay(const std::string &text,int &serial){
 if(text.size()!=10||text[4]!='-'||text[7]!='-')return false;
 for(std::size_t i=0;i<text.size();++i)if(i!=4&&i!=7&&(text[i]<'0'||text[i]>'9'))return false;
 const int year=std::stoi(text.substr(0,4)),month=std::stoi(text.substr(5,2)),day=std::stoi(text.substr(8,2));
 constexpr int months[]={31,28,31,30,31,30,31,31,30,31,30,31};
 if(year<1900||year>9998||month<1||month>12||day<1||day>months[month-1]+(month==2&&leap(year)?1:0))return false;
 serial=yearStart(year)+day-1;for(int m=1;m<month;++m)serial+=months[m-1]+(m==2&&leap(year)?1:0);return true;
}
std::string dayText(int serial){
 int year=1970;while(serial<yearStart(year))--year;while(serial>=yearStart(year+1))++year;
 int day=serial-yearStart(year),month=1;constexpr int months[]={31,28,31,30,31,30,31,31,30,31,30,31};
 while(day>=months[month-1]+(month==2&&leap(year)?1:0)){day-=months[month-1]+(month==2&&leap(year)?1:0);++month;}
 std::ostringstream out;out<<std::setfill('0')<<std::setw(4)<<year<<'-'<<std::setw(2)<<month<<'-'<<std::setw(2)<<day+1;return out.str();
}
Features features(int firstSerial,int offset,int trainingDays){
 Features x{};x[0]=1;x[1]=static_cast<double>(offset)/std::max(1,trainingDays-1);
 const int weekday=((firstSerial+offset+4)%7+7)%7; // Sunday=0; 1970-01-01 was Thursday.
 if(weekday!=0)x[weekday+1]=1;return x;
}
struct Model {Features weights{};int firstSerial=0,days=0;};
bool fit(const std::vector<double> &series,int days,int firstSerial,Model &model){
 std::array<std::array<double,dimensions+1>,dimensions> matrix{};
 for(int i=0;i<days;++i){
  const auto x=features(firstSerial,i,days);
  for(int row=0;row<dimensions;++row){for(int col=0;col<dimensions;++col)matrix[row][col]+=x[row]*x[col];matrix[row][dimensions]+=x[row]*series[static_cast<std::size_t>(i)];}
 }
 // Ridge lambda=1, excluding the intercept; prevents unstable sparse weekdays.
 for(int j=1;j<dimensions;++j)matrix[j][j]+=1.0;
 for(int col=0;col<dimensions;++col){
  int pivot=col;for(int row=col+1;row<dimensions;++row)if(std::abs(matrix[row][col])>std::abs(matrix[pivot][col]))pivot=row;
  if(!std::isfinite(matrix[pivot][col])||std::abs(matrix[pivot][col])<1e-12)return false;
  std::swap(matrix[col],matrix[pivot]);const double divisor=matrix[col][col];
  for(int j=col;j<=dimensions;++j)matrix[col][j]/=divisor;
  for(int row=0;row<dimensions;++row)if(row!=col){const double factor=matrix[row][col];for(int j=col;j<=dimensions;++j)matrix[row][j]-=factor*matrix[col][j];}
 }
 model.firstSerial=firstSerial;model.days=days;
 for(int i=0;i<dimensions;++i){model.weights[i]=matrix[i][dimensions];if(!std::isfinite(model.weights[i]))return false;}return true;
}
double estimate(const Model &model,int offset){
 const auto x=features(model.firstSerial,offset,model.days);double result=0;
 for(int i=0;i<dimensions;++i)result+=model.weights[i]*x[i];
 return std::isfinite(result)?std::max(0.0,result):std::numeric_limits<double>::quiet_NaN();
}
}
Prediction predict(const std::vector<double> &series,const std::string &firstDay){
 Prediction out;out.historyDays=static_cast<int>(series.size());int firstSerial=0;
 if(!parseDay(firstDay,firstSerial)){out.status=Status::invalid;return out;}
 for(double units:series)if(!std::isfinite(units)||units<0){out.status=Status::invalid;return out;}
 if(series.size()<minimumDays)return out;
 const int n=static_cast<int>(series.size()),trainingDays=n-horizon;Model validation;
 out.modelAvailable=fit(series,trainingDays,firstSerial,validation);
 for(int i=trainingDays;i<n;++i){
  out.baselineMae+=std::abs(series[static_cast<std::size_t>(i)]-series[static_cast<std::size_t>(i-horizon)])/horizon;
  if(out.modelAvailable){const double predicted=estimate(validation,i);if(!std::isfinite(predicted))out.modelAvailable=false;else out.modelMae+=std::abs(series[static_cast<std::size_t>(i)]-predicted)/horizon;}
 }
 out.usesModel=out.modelAvailable&&std::isfinite(out.modelMae)&&out.modelMae+1e-9<out.baselineMae;
 Model full;if(out.usesModel&&!fit(series,n,firstSerial,full))out.usesModel=false;
 for(int i=0;i<horizon;++i){const double next=out.usesModel?estimate(full,n+i):series[static_cast<std::size_t>(n-horizon+i)];out.units+=next;}
 if(!std::isfinite(out.units)||!std::isfinite(out.baselineMae)){out.status=Status::invalid;return out;}
 out.status=Status::ready;return out;
}
bool analyze(const std::string &today,Report &report,std::string &error){
 report={};error.clear();int todaySerial=0;
 if(!parseDay(today,todaySerial)){error="تاريخ التحليل غير صحيح. استخدم YYYY-MM-DD.";return false;}
 report.trainingStart=dayText(todaySerial-lookbackDays);report.trainingEnd=dayText(todaySerial-1);
 report.forecastStart=today;report.forecastEnd=dayText(todaySerial+horizon-1);
 const auto quotedToday=DB::quote(today),quotedStart=DB::quote(report.trainingStart);
 const auto products=DB::query("SELECT p.id,p.name,p.stock,p.stock_limited,s.first_sale FROM products p LEFT JOIN (SELECT t.product_id,MIN(substr(i.date,1,10)) first_sale FROM invoice_items t JOIN invoices i ON i.id=t.invoice_id WHERE i.manual=0 AND i.sale_status<>'void' AND substr(i.date,1,10)<"+quotedToday+" GROUP BY t.product_id) s ON s.product_id=p.id ORDER BY p.name,p.id");
 if(!DB::error().empty()){error=DB::error();return false;}
 const auto sales=DB::query("SELECT t.product_id,substr(i.date,1,10) day,SUM(t.qty) units FROM invoice_items t JOIN invoices i ON i.id=t.invoice_id WHERE i.manual=0 AND i.sale_status<>'void' AND substr(i.date,1,10)>="+quotedStart+" AND substr(i.date,1,10)<"+quotedToday+" GROUP BY t.product_id,substr(i.date,1,10)");
 if(!DB::error().empty()){error=DB::error();return false;}
 std::map<std::string,std::vector<Row>> grouped;for(const auto &sale:sales)grouped[value(sale,"product_id")].push_back(sale);
 for(const auto &row:products){
  Product product;product.id=value(row,"id");product.name=value(row,"name");product.stock=number(row,"stock");product.stockLimited=number(row,"stock_limited")!=0;
  int firstSerial=0;const auto first=value(row,"first_sale");
  if(!std::isfinite(product.stock)||product.stock<0)product.prediction.status=Status::invalid;
  else if(!first.empty()){
   if(!parseDay(first,firstSerial))product.prediction.status=Status::invalid;
   else{
    firstSerial=std::max(firstSerial,todaySerial-lookbackDays);std::vector<double> series(static_cast<std::size_t>(todaySerial-firstSerial),0);bool valid=true;
    for(const auto &sale:grouped[product.id]){int serial=0;const double units=number(sale,"units");if(!parseDay(value(sale,"day"),serial)||!std::isfinite(units)||units<0){valid=false;break;}if(serial>=firstSerial&&serial<todaySerial)series[static_cast<std::size_t>(serial-firstSerial)]+=units;}
    if(valid)product.prediction=predict(series,dayText(firstSerial));else product.prediction.status=Status::invalid;
   }
  }
  if(product.prediction.status==Status::ready){++report.eligible;if(product.prediction.usesModel)++report.modelsSelected;if(product.stockLimited)product.reorder=std::max(0.0,std::ceil(product.prediction.units-product.stock));}
  report.products.push_back(std::move(product));
 }
 std::stable_sort(report.products.begin(),report.products.end(),[](const Product &a,const Product &b){if(a.reorder!=b.reorder)return a.reorder>b.reorder;return a.name<b.name;});
 return true;
}
bool demo(const std::string &today,Report &report,std::string &error){
 report={};error.clear();int serial=0;
 if(!parseDay(today,serial)){error="تاريخ العرض التجريبي غير صحيح.";return false;}
 report.trainingStart=dayText(serial-70);report.trainingEnd=dayText(serial-1);report.forecastStart=today;report.forecastEnd=dayText(serial+horizon-1);
 for(int example=0;example<2;++example){
  std::vector<double> series;for(int i=0;i<70;++i)series.push_back(example==0?3+i/2:3+i%7);
  Product product;product.id="demo-"+std::to_string(example);product.name=example==0?"تجريبي: مبيعات متزايدة":"تجريبي: نمط أسبوعي";product.stockLimited=true;product.stock=10;
  product.prediction=predict(series,report.trainingStart);product.reorder=std::max(0.0,std::ceil(product.prediction.units-product.stock));
  if(product.prediction.status==Status::ready){++report.eligible;if(product.prediction.usesModel)++report.modelsSelected;}
  report.products.push_back(std::move(product));
 }
 return true;
}
}
