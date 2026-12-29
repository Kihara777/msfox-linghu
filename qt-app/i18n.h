#pragma once
#include <QString>
// 轻量本地化：源文本为中文；按当前语言查表（i18n/<lang>.json），查不到回退源文本。
QString T(const char *src);
