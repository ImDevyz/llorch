#pragma once
#include <stdbool.h>

void ui_start();
void print(const char* text, bool is_think);
void print_chat();
void sysmsg(const char* text, ...);
void syserr(const char* text, ...);
void modelans();
void print_begin(void);
void print_flush(void);
