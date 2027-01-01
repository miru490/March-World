#pragma once
namespace DormMapK {
inline constexpr const TCHAR* Digest=TEXT("69C3EC0FCA3CFB06C748DA7FA4C35DB00CFFD1AE10D4A114DFE69D3EAF0A10C9");
inline bool Retired(const TCHAR* Name) { return FCString::Strcmp(Name,TEXT("Keys.base"))==0 || FCString::Strcmp(Name,TEXT("Keys.escape"))==0 || FCString::Strcmp(Name,TEXT("Keys.nav"))==0 || FCString::Strcmp(Name,TEXT("Keys.row0"))==0 || FCString::Strcmp(Name,TEXT("Keys.row1"))==0 || FCString::Strcmp(Name,TEXT("Keys.row2"))==0 || FCString::Strcmp(Name,TEXT("Keys.row3"))==0 || FCString::Strcmp(Name,TEXT("Keys.space"))==0; }
}
