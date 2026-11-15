#pragma once
namespace Ui {
// Language belongs to the active session. Admin continues to use Arabic.
inline bool english=false;
inline const wchar_t *choose(const wchar_t *arabic,const wchar_t *englishText){return english?englishText:arabic;}
}
