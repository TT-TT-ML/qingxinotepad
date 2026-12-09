/*
  Small helpers for laying out Win32 dialogs from measured text instead of
  hard-coded pixel widths — keeps German / Russian / Turkish labels from
  being cut off.
*/

#pragma once

#include <windows.h>
#include <string>

// 对话框统一用的字体
HFONT UiFont();

// 单行文字实际像素宽度
int TextWidth(HFONT font, const wchar_t *text);
int TextWidth(HFONT font, const std::wstring &text);

// 按文字宽度给按钮/勾选框算宽度（只增不减）
int FitButtonWidth(HFONT font, const std::wstring &text, int extra = 26, int minWidth = 0);

// 按文字宽度给 STATIC 标签算宽度
int FitLabelWidth(HFONT font, const std::wstring &text, int extra = 16);

// 建一个按文字量好宽度的按钮，返回句柄
HWND CreateFitButton(HWND parent, HFONT font, int x, int y, int height, int id, DWORD style,
                     const std::wstring &text, int extra = 26, int minWidth = 0);

// 把对话框里已建好的子控件全部换成同一字体（量宽度和显示字体必须一致，否则还是会截断）
void ApplyUiFontToChildren(HWND parent, HFONT font);