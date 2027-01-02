// Definitive Edition: The button in the main menu that tells about a new version, and the windows that load and start its setup. See Platform/Update.h
#pragma once

class GameWindow;

void UpdateNotice_init(GameWindow *parent); ///< of the main menu. Asks the website the first time, when the player has not switched that off.
bool UpdateNotice_update(bool isMenuShown); ///< true when the setup was started and the game has to close
bool UpdateNotice_press(const GameWindow *control); ///< true when this is the button
void UpdateNotice_shutdown();
