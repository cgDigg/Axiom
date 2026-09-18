#if _WIN32
#include "object.hpp"
#include <windows.h>
AXIOM_C_EXPORT Axiom::int _FMessageBoxAxstringstringiiv(Axiom::String title, Axiom::String message, Axiom::Int icon, Axiom::Int buttons) {
	Axiom::Int uType = 0;
	switch (icon) {
	case 0: uType |= MB_ICONINFORMATION; break;
	case 1: uType |= MB_ICONWARNING; break;
	case 2: uType |= MB_ICONERROR; break;
	default: uType |= MB_ICONINFORMATION; break;
	}
	switch (buttons) {
	case 0: uType |= MB_OK; break;
	case 1: uType |= MB_OKCANCEL; break;
	case 2: uType |= MB_YESNO; break;
	default: uType |= MB_OK; break;
	}
	return MessageBoxA(NULL, message, title, uType);
}
AXIOM_C_EXPORT Axiom::Void _FCreateProcessAXstringbiv(Axiom::String applicationName, Axiom::Bool inheritHandles, Axiom::Int creationFlags) {
	STARTUPINFOA si;
	char* cmdLine = _strdup(applicationName);
	PROCESS_INFORMATION pi;
	ZeroMemory(&si, sizeof(si));
	si.cb = sizeof(si);
	ZeroMemory(&pi, sizeof(pi));
	CreateProcessA(applicationName, cmdLine, NULL, NULL, inheritHandles, creationFlags, NULL, NULL, &si, &pi);
	CloseHandle(pi.hProcess);
	CloseHandle(pi.hThread);
}
AXIOM_C_EXPORT Axiom::Int _FCmdsi(Axiom::String commandLine) {
	return system(commandLine);
}
#else
#error "This file is only for Windows builds."
#endif