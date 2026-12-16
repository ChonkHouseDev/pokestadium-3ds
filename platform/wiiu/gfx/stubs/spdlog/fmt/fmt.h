#pragma once
// Sin spdlog: los mensajes de libultraship van al registro del juego (solo el texto, sin los valores) para
// saber en la consola en que paso falla algo. Los INFO solo los primeros 300 (los de arranque).
extern "C" void ps_spdlog_line(char level, const char* text);
template <class... A> inline void ps_spdlog(char level, const char* text, A&&...) { ps_spdlog_line(level, text); }
template <class T, class... A> inline void ps_spdlog(char level, const T&, A&&...) { ps_spdlog_line(level, "(mensaje con formato)"); }
#define SPDLOG_TRACE(...) ((void) 0)
#define SPDLOG_DEBUG(...) ((void) 0)
#define SPDLOG_INFO(...) ps_spdlog('I', __VA_ARGS__)
#define SPDLOG_WARN(...) ps_spdlog('W', __VA_ARGS__)
#define SPDLOG_ERROR(...) ps_spdlog('E', __VA_ARGS__)
#define SPDLOG_CRITICAL(...) ps_spdlog('C', __VA_ARGS__)
