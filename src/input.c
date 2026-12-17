/* milkshake
 * 
 * Copyright (c) 2026 derpyzza
 * 
 * This file is released under the terms of the MIT license.
 * Read LICENSE for more information.
 *
 * no LLMS were used to write the code in this library.
*/ 

#include "internal.h"
#include <cglm/struct.h>

bool
ms_is_key_pressed(int key) {
  return G_core.keyboard.keystate[key] && !(G_core.keyboard.prev_state[key]);
}

bool
ms_is_key_released(int key) {
  return !G_core.keyboard.keystate[key];
}

bool
ms_is_key_down(int key) {
  return G_core.keyboard.keystate[key] && G_core.keyboard.prev_state[key];
}

int ms_get_key_pressed  ( void ) {
  return G_core.keyboard.last_pressed;
}

int ms_get_key_released ( void ) {
  return G_core.keyboard.last_released;
}

bool
ms_is_mouse_pressed(u8 key) {
  return
    (G_core.mouse.btn_state & SDL_BUTTON_MASK(key))
    && !(G_core.mouse.prev_state & SDL_BUTTON_MASK(key));
}

bool
ms_is_mouse_released(u8 key) {
  return !(G_core.mouse.btn_state & SDL_BUTTON_MASK(key));
}

bool
ms_is_mouse_down(u8 key) {
  return
    (G_core.mouse.btn_state & SDL_BUTTON_MASK(key))
    && (G_core.mouse.prev_state & SDL_BUTTON_MASK(key));
}

vec2s ms_mouse_pos (void) {
  return G_core.mouse.pos;
}

f32 ms_mouse_x (void) {
  return G_core.mouse.pos.x;
}

f32 ms_mouse_y (void) {
  return G_core.mouse.pos.y;
}

vec2s ms_mouse_delta (void) {
  return G_core.mouse.pos_delta;
}

f32 ms_mouse_delta_x (void) {
  return G_core.mouse.pos_delta.x;
}

f32 ms_mouse_delta_y (void) {
  return G_core.mouse.pos_delta.y;
}

f32 ms_mouse_scroll_amt (void) {
  return G_core.mouse.scroll;
}

f32 ms_mouse_scroll_delta (void) {
  return G_core.mouse.scroll - G_core.mouse.prev_scroll;
}

bool ms_is_button_down(uint g, u8 b) {
  return G_core.gamepad[g].active
      && G_core.gamepad[g].btn_state[b]
      && G_core.gamepad[g].prev_button_state[b];
}

bool ms_is_button_pressed(uint g, u8 b) {
  return G_core.gamepad[g].active
      && G_core.gamepad[g].btn_state[b]
      && !G_core.gamepad[g].prev_button_state[b];
}

bool ms_is_button_up(uint g, u8 b) {
  return G_core.gamepad[g].active && !G_core.gamepad[g].btn_state[b];
}

// TODO: Make this configurable instead. for now though i'll just leave it as a constant.
#define MS_STICK_DEADZONE 0.20f

vec2s ms_get_stick(int g, u8 stick) {
  vec2s v = GLMS_VEC2_ZERO;
  if (!G_core.gamepad[g].active) return v;

  v.x =
    SDL_GetGamepadAxis(
      G_core.gamepad[g].handle,
      stick ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_LEFTX
    ) / 32767.f;
  v.y =
    SDL_GetGamepadAxis(
      G_core.gamepad[g].handle,
      stick ? SDL_GAMEPAD_AXIS_RIGHTY : SDL_GAMEPAD_AXIS_LEFTY
    ) / 32767.f;

  f32 mag = glms_vec2_norm(v);
  if (mag <= MS_STICK_DEADZONE) return GLMS_VEC2_ZERO;

  f32 scaled = (mag - MS_STICK_DEADZONE) / (1.f - MS_STICK_DEADZONE);
  return glms_vec2_scale(glms_vec2_normalize(v), scaled > 1.f ? 1.f : scaled);
}

f32 ms_get_stick_axis_x(int g, u8 stick) {
  return ms_get_stick(g, stick).x;
}

f32 ms_get_stick_axis_y(int g, u8 stick) {
  return ms_get_stick(g, stick).y;
}

bool ms_is_gamepad_active(int id) {
  return G_core.gamepad[id].active;
}
