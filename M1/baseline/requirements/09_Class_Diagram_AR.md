# Class Diagram مخطط الأصناف والهياكل
الرسم يعكس C++ في النسخة الحالية؛ الجداول ليست أصنافًا افتراضية. Class_Diagram يعرض Pdf::Document والهياكل الأساسية، وModule_Dependencies يعرض اعتماد وحدات namespaces.

## تفسير الرموز
«class» صنف فعلي، و«struct» هيكل فعلي، و«namespace» مساحة أسماء تضم دوال وليست صنفًا. المعين الأسود يعني احتواء بالقيمة؛ الصفر أو أكثر يقابل vector. الخط المتقطع في رسم الوحدات يعني اعتمادًا بالدوال. لا توجد وراثة مرسومة لأن المصدر المعروض لا ينفذ وراثة بين هذه الأنواع.

## التتبع إلى المصدر
Field وFormData وReceiptCanvas في main.cpp. Pdf::Document وPage في pdf.h، وPage نوع خاص داخل Document. Forecast::Report وProduct وPrediction وStatus في forecast.h. Reports::Stats في reports.h وCoupons::Coupon في coupons.h.
Row وRows في db.h اسمان بديلان إلى map<string,string> وvector<Row> وليسا صنفين للمنتج أو الفاتورة. Forecast::Product تمثيل للتحليل وليس كيان المنتج العام في الواجهة. Credential داخل auth.cpp وModel الداخلي في forecast.cpp تفاصيل تنفيذ لم تُدرج في الرسم المختصر، لذلك الرسم يركز على الأنواع الأساسية ولا يدعي عرض كل نوع مساعد.
