/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef SETTINGS_H
#define SETTINGS_H


#include <Entry.h>
#include <Rect.h>

#include <vector>


// The settings all windows share, kept in ~/config/settings/Renku Explorer
namespace Settings {

void		Load();
void		Save();

BRect		Frame(BRect fallback);
void		SetFrame(BRect frame);

int32		Int(const char* name, int32 fallback);
void		SetInt(const char* name, int32 value);
bool		Bool(const char* name, bool fallback);
void		SetBool(const char* name, bool value);
float		Float(const char* name, float fallback);
void		SetFloat(const char* name, float value);

std::vector<entry_ref> Favorites();
void		AddFavorite(const entry_ref& ref);
void		RemoveFavorite(const entry_ref& ref);

}	// namespace Settings


#endif	// SETTINGS_H
