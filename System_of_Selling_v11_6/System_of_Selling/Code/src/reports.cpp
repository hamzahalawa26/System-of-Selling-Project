#include "reports.h"
#include <iomanip>
#include <sstream>
namespace {
std::string n(double v){std::ostringstream s;s<<std::fixed<<std::setprecision(6)<<v;return s.str();}
bool fail(std::string &error,const std::string &message){error=message;DB::execute("ROLLBACK");return false;}
Reports::Stats stored(const Row &r){Reports::Stats s;s.sales=number(r,"sales_total");s.cost=number(r,"cost_total");s.profit=number(r,"profit_total");s.margin=number(r,"profit_margin");s.cash=number(r,"cash_total");s.card=number(r,"card_total");s.discount=number(r,"discount_total");s.share=number(r,"sales_share");s.orders=(int)number(r,"order_count");s.units=(int)number(r,"unit_count");s.voids=(int)number(r,"void_count");return s;}
}
namespace Reports {
Row bestSeller(const std::string &day){
 const auto rows=DB::query("SELECT COALESCE(p.name,MAX(t.name)) name,SUM(t.qty) units FROM invoice_items t JOIN invoices i ON i.id=t.invoice_id LEFT JOIN products p ON p.id=t.product_id WHERE i.manual=0 AND i.sale_status<>'void' AND substr(i.date,1,10)="+DB::quote(day)+" GROUP BY CASE WHEN t.product_id IS NULL THEN 'name:'||t.name ELSE 'id:'||t.product_id END ORDER BY units DESC,name ASC LIMIT 1");
 return rows.empty()?Row{}:rows.front();
}
bool summarize(const std::string &predicate,Stats &out){
 const std::string active="i.sale_status<>'void'";
 const std::string sql="SELECT COALESCE(SUM(CASE WHEN "+active+" THEN 1 ELSE 0 END),0) orders,"
 "COALESCE(SUM(CASE WHEN "+active+" THEN i.grand_total ELSE 0 END),0) sales,"
 "COALESCE(SUM(CASE WHEN "+active+" THEN i.discount_amount ELSE 0 END),0) discount,"
 "COALESCE(SUM(CASE WHEN "+active+" AND i.pay_method='cash' THEN i.paid_amount ELSE 0 END),0) cash,"
 "COALESCE(SUM(CASE WHEN "+active+" AND i.pay_method='card' THEN i.paid_amount ELSE 0 END),0) card,"
 "COALESCE(SUM(CASE WHEN "+active+" THEN (SELECT COALESCE(SUM(t.cost_price*t.qty),0) FROM invoice_items t WHERE t.invoice_id=i.id) ELSE 0 END),0) cost,"
 "COALESCE(SUM(CASE WHEN "+active+" THEN (SELECT COALESCE(SUM(t.qty),0) FROM invoice_items t WHERE t.invoice_id=i.id) ELSE 0 END),0) units,"
 "COALESCE(SUM(CASE WHEN i.sale_status='void' THEN 1 ELSE 0 END),0) voids FROM invoices i WHERE i.manual=0 AND ("+predicate+")";
 const auto rows=DB::query(sql);if(rows.empty())return false;
 const Row &r=rows.front();out=Stats{};out.sales=number(r,"sales");out.cost=number(r,"cost");out.cash=number(r,"cash");out.card=number(r,"card");out.discount=number(r,"discount");out.orders=(int)number(r,"orders");out.units=(int)number(r,"units");out.voids=(int)number(r,"voids");out.profit=out.sales-out.cost;out.margin=out.sales>0?100.0*out.profit/out.sales:0.0;return true;
}
bool shiftStats(long long id,const std::string &day,Stats &out){
 const std::string shift="i.shift_id="+std::to_string(id),date="substr(i.date,1,10)="+DB::quote(day);
 Stats today,part;if(!summarize(shift,out)||!summarize(date,today)||!summarize(shift+" AND "+date,part))return false;
 out.share=today.sales>0?100.0*part.sales/today.sales:0.0;return true;
}
bool beginShift(const std::string &key,const std::string &name,const std::string &stamp,long long &id,std::string &error){
 if(!DB::execute("BEGIN IMMEDIATE")){error=DB::error();return false;}
 const auto rows=DB::query("SELECT id FROM shifts WHERE user_key="+DB::quote(key)+" AND status='open' ORDER BY id DESC LIMIT 1");
 if(!DB::error().empty())return fail(error,DB::error());
 if(rows.empty()){
  if(!DB::execute("INSERT INTO shifts(user_key,user_name,opened_at) VALUES("+DB::quote(key)+","+DB::quote(name)+","+DB::quote(stamp)+")"))return fail(error,DB::error());
  id=DB::lastId();
 }else id=std::stoll(value(rows.front(),"id"));
 if(!DB::execute("COMMIT"))return fail(error,DB::error());
 return true;
}
bool closeShift(long long id,const std::string &key,const std::string &stamp,Stats &out,std::string &error){
 if(!DB::execute("BEGIN IMMEDIATE")){error=DB::error();return false;}
 auto rows=DB::query("SELECT * FROM shifts WHERE id="+std::to_string(id)+" AND user_key="+DB::quote(key)+" AND status='open'");
 if(rows.empty())return fail(error,"الشيفت غير مفتوح لهذا الحساب");
 if(!shiftStats(id,stamp.substr(0,10),out))return fail(error,DB::error());
 const std::string sql="UPDATE shifts SET status='closed',closed_at="+DB::quote(stamp)+",sales_total="+n(out.sales)+",cost_total="+n(out.cost)+",profit_total="+n(out.profit)+",profit_margin="+n(out.margin)+",cash_total="+n(out.cash)+",card_total="+n(out.card)+",discount_total="+n(out.discount)+",sales_share="+n(out.share)+",order_count="+std::to_string(out.orders)+",unit_count="+std::to_string(out.units)+",void_count="+std::to_string(out.voids)+" WHERE id="+std::to_string(id)+" AND status='open'";
 if(!DB::execute(sql)||DB::changes()!=1)return fail(error,DB::error());
 if(!DB::execute("COMMIT"))return fail(error,DB::error());
 return true;
}
bool loadShift(long long id,Row &row,Stats &out){
 auto rows=DB::query("SELECT * FROM shifts WHERE id="+std::to_string(id));if(rows.empty())return false;row=rows.front();
 if(value(row,"status")=="closed"){out=stored(row);return true;}
 // Caller supplies the local date for live summaries via shiftStats; this fallback uses last sale/open date.
 auto dates=DB::query("SELECT MAX(date) date FROM invoices WHERE shift_id="+std::to_string(id));
 const std::string day=dates.empty()||value(dates.front(),"date").empty()?value(row,"opened_at").substr(0,10):value(dates.front(),"date").substr(0,10);
 return shiftStats(id,day,out);
}
bool voidSale(long long invoiceId,std::string &error){
 if(!DB::execute("BEGIN IMMEDIATE")){error=DB::error();return false;}
 auto rows=DB::query("SELECT i.*,s.status shift_status FROM invoices i LEFT JOIN shifts s ON s.id=i.shift_id WHERE i.id="+std::to_string(invoiceId));
 if(rows.empty())return fail(error,"الفاتورة غير موجودة");
 const Row r=rows.front();
 if(value(r,"sale_status")=="void")return fail(error,"الفاتورة ملغاة مسبقاً");
 if(number(r,"manual")!=0)return fail(error,"الذمة اليدوية لا تُلغى كعملية بيع");
 if(number(r,"shift_id")>0&&value(r,"shift_status")!="open")return fail(error,"لا يمكن تعديل فاتورة تابعة لشيفت مغلق");
 auto items=DB::query("SELECT product_id,qty FROM invoice_items WHERE invoice_id="+std::to_string(invoiceId));
 if(!DB::error().empty())return fail(error,DB::error());
 for(const auto &item:items){if(value(item,"product_id").empty())continue;
  if(!DB::execute("UPDATE products SET stock=stock+"+value(item,"qty")+" WHERE id="+value(item,"product_id")+" AND stock_limited=1"))return fail(error,DB::error());
 }
 if(!DB::execute("UPDATE invoices SET sale_status='void' WHERE id="+std::to_string(invoiceId)))return fail(error,DB::error());
 if(!DB::execute("COMMIT"))return fail(error,DB::error());
 return true;
}
}
