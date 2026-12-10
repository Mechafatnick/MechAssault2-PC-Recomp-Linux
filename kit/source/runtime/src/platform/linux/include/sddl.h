/* <sddl.h>: security descriptor strings. Linux has no Windows ACLs: conversion fails, as on a system without them. */
#pragma once
#include <windows.h>
#define SDDL_REVISION_1 1
static inline BOOL ConvertStringSecurityDescriptorToSecurityDescriptorW(LPCWSTR s, DWORD rev, PSECURITY_DESCRIPTOR *sd, PULONG size)
{ (void)s; (void)rev; if (sd) *sd = NULL; if (size) *size = 0; SetLastError(ERROR_NOT_SUPPORTED); return FALSE; }
static inline BOOL ConvertStringSecurityDescriptorToSecurityDescriptorA(LPCSTR s, DWORD rev, PSECURITY_DESCRIPTOR *sd, PULONG size)
{ (void)s; (void)rev; if (sd) *sd = NULL; if (size) *size = 0; SetLastError(ERROR_NOT_SUPPORTED); return FALSE; }
