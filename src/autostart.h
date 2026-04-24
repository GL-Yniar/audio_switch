#pragma once

bool IsAutoStartEnabled();
void SetAutoStart(bool enable);
bool& AutoStartRef();  // reference to global state for menu check
