/* milkshake
 * 
 * Copyright (c) 2026 derpyzza
 * 
 * This file is released under the terms of the MIT license.
 * Read LICENSE for more information.
 *
 * no LLMS were used to write the code in this library.
*/ 

#include "glad/glad.h"
#include "internal.h"
#include "milkshake/milkshake.h"
#include <GL/gl.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>

struct _core G_core;

static handle_events_cb user_event_cb = NULL;

void ms_set_event_callback(handle_events_cb cb) {
	user_event_cb = cb;
}

ms_window ms_init_window(int width, int height, const char* title, int flags) {
#	ifdef __linux__ 
	// TODO: compiler flag for forcing wayland
	SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
#	endif
	dlog_init(DLOG_TRACE);

	ms_window out = {0};

	out.width = width;
	out.height = height;
	out.title = (char*)title;

	u32 sdl_flags =
	  	SDL_INIT_VIDEO
	  | SDL_INIT_AUDIO
	  | SDL_INIT_EVENTS
	  | SDL_INIT_GAMEPAD
	;
	CRASH_SDL(SDL_Init(sdl_flags) < 0, "Could not init SDL");

	SDL_GL_SetAttribute( SDL_GL_CONTEXT_MAJOR_VERSION, 3 );
	SDL_GL_SetAttribute( SDL_GL_CONTEXT_MINOR_VERSION, 3 );
	SDL_GL_SetAttribute( SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE );
	SDL_GL_SetAttribute( SDL_GL_MULTISAMPLEBUFFERS, 1 );
	SDL_GL_SetAttribute( SDL_GL_MULTISAMPLESAMPLES, 16 );

	u32 window_flags =
		  SDL_WINDOW_OPENGL
		| SDL_WINDOW_RESIZABLE
		| SDL_WINDOW_HIGH_PIXEL_DENSITY
		;
	out.handle = SDL_CreateWindow(
		out.title,
		out.width,
		out.height,
		window_flags
	);

	CRASH_SDL(out.handle == NULL, "Window is NULL");

	out.gl_ctx = SDL_GL_CreateContext(out.handle);
	if(!gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) printf("Failed to load gl"), exit(-1);
	
	if( (flags & MS_WindowFlag_MsaaX4) == MS_WindowFlag_MsaaX4 ) {
	  glEnable(GL_MULTISAMPLE);
	}
	SDL_GL_MakeCurrent(out.handle, out.gl_ctx);
	// SDL_SetWindowRelativeMouseMode(out.handle, true);
	// vsync. 0 is off, 1 is on
	SDL_GL_SetSwapInterval(IS_FLAG_SET(flags, MS_WindowFlag_EnableVsync));	

	int count;
	SDL_JoystickID * pad_list = SDL_GetGamepads(&count);

	int opened = 0;
	for(int i = 0; i < count; i++) {
		SDL_Gamepad * pad = SDL_OpenGamepad(pad_list[i]);
		if(!pad) continue;
		G_core.gamepad[i].active = true;
		G_core.gamepad[i].id = pad_list[i];
		G_core.gamepad[i].handle = pad;
		opened++;
	}
	G_core.active_gamepads = opened;
	SDL_free(pad_list);

	return out;
}

int ms_num_drawcalls(void) {
	return G_core.stats.num_draw_calls;
}

bool ms_should_quit(void) {
	return G_core.should_quit;
}

static void _open_gamepad(SDL_JoystickID id) {
	SDL_Gamepad * pad = SDL_OpenGamepad(id);
	for(int i = 0; i < MS_MAX_GAMEPADS; i++) {
		if(!G_core.gamepad[i].active) {
			G_core.gamepad[i].active = true;
			G_core.gamepad[i].id = id;
			G_core.gamepad[i].handle = pad;
			G_core.active_gamepads++;
			break;
		}
	}
}

static void _close_gamepad(SDL_JoystickID id) {
	for(int i = 0; i < MS_MAX_GAMEPADS; i++) {
		if(G_core.gamepad[i].id == id) {
			G_core.gamepad[i].active = false;
			G_core.gamepad[i].id = 0;
			SDL_CloseGamepad(G_core.gamepad[i].handle);
			G_core.gamepad[i].handle = NULL;
			G_core.active_gamepads--;
			break;
		}
	}
}

static int _find_gamepad(SDL_JoystickID id) {
	for(int i = 0; i < MS_MAX_GAMEPADS; i++) {
		if(G_core.gamepad[i].id == id) {
			return i;
		}
	}
	return -1;
}

void ms_update(void) {
	G_core.stats.prev_num_draw_calls = G_core.stats.num_draw_calls;
	G_core.stats.num_draw_calls = 0;

  memcpy(G_core.keyboard.prev_state, G_core.keyboard.keystate, MS_KEY_COUNT);
  for (int i = 0; i < MS_MAX_GAMEPADS; i++) {
    memcpy(G_core.gamepad[i].prev_button_state, G_core.gamepad[i].btn_state, SDL_GAMEPAD_BUTTON_COUNT);
  }
  G_core.gamepad_used_frame = false;

	SDL_Event ev;
	while(SDL_PollEvent(&ev)) {
		switch(ev.type) {
			case SDL_EVENT_QUIT: G_core.should_quit = true; break;
			
			case SDL_EVENT_MOUSE_WHEEL: {
				f32 scroll = ev.wheel.y;
				if(ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) scroll *= -1;
				G_core.mouse.scroll_accum += scroll;
				break;
			}

			case SDL_EVENT_KEY_DOWN: {
				G_core.keyboard.keystate[ev.key.scancode] = true;
				G_core.keyboard.last_pressed = ev.key.scancode;
				break;
			}

			case SDL_EVENT_KEY_UP: {
				G_core.keyboard.keystate[ev.key.scancode] = false;
				G_core.keyboard.last_released = ev.key.scancode;
				break;
			}

			case SDL_EVENT_GAMEPAD_ADDED: {
				if(SDL_IsGamepad(ev.gdevice.which)) {
					_open_gamepad(ev.gdevice.which);
				}
				break;
			}

			case SDL_EVENT_GAMEPAD_REMOVED: {
				_close_gamepad(ev.gdevice.which);
				break;
			}

			case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
			case SDL_EVENT_GAMEPAD_BUTTON_UP: {
				int slot = _find_gamepad(ev.gbutton.which);
				if (slot >= 0) {
				  u8 b = ev.gbutton.button;
				  G_core.gamepad[slot].btn_state[b] = ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
				  if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
				  	G_core.gamepad[slot].last_pressed = b;
				  } else {
						G_core.gamepad[slot].last_released = b;
					}
				}
				break;
			}
			case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
		    int slot = _find_gamepad(ev.gaxis.which);
	    	// deadzone, skip drift
		    if (slot >= 0 && SDL_abs(ev.gaxis.value) > 8000) {
		      G_core.gamepad_used_frame = true;
		    }
		    break;
		  }
		}

		if(user_event_cb != NULL) {
			user_event_cb(ev);
		}
	}
	
  G_core.mouse.prev_scroll = G_core.mouse.scroll;
  G_core.mouse.scroll = G_core.mouse.scroll_accum;
  G_core.mouse.scroll_accum = 0;
  G_core.mouse.prev_state = G_core.mouse.btn_state;

  float mx, my;
  G_core.mouse.btn_state = SDL_GetMouseState(&mx, &my);

  G_core.mouse.pos.x = mx;
  G_core.mouse.pos.y = my;

  SDL_GetRelativeMouseState(&mx, &my);
	G_core.mouse.pos_delta.x = mx;
	G_core.mouse.pos_delta.y = my;
}
