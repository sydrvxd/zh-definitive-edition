// Definitive Edition: Automated network test. Two game instances on one computer play a LAN match with AI players
// and compare their simulation. Only active with the command line argument -lanSelfTest.
#pragma once

void LanSelfTest_configure(const char* spec);
bool LanSelfTest_isActive();
unsigned int LanSelfTest_getAddress(); // 127.0.N.x, test games never listen on a real network card
bool LanSelfTest_isFast();
bool LanSelfTest_isMeasuring(); // the picture is drawn as often as possible
bool LanSelfTest_isFrozen();    // the logic does not go on
bool LanSelfTest_skipDraw();
void LanSelfTest_onDrawn(int triangles, int drawCalls);
bool LanSelfTest_losePacket();
bool LanSelfTest_isCut(); // like a cable that is not plugged in
bool LanSelfTest_skipCRCCheck(unsigned int frame);
bool LanSelfTest_allowRepair();
void LanSelfTest_log(const char* text);
void LanSelfTest_onRepairStage(int stage);
void LanSelfTest_dumpObjects();
void LanSelfTest_onRandomValue(const char* file, int line);
bool LanSelfTest_useOldRetry();
void LanSelfTest_update();
void LanSelfTest_dirtyStack(); // option dirt: different leftovers in the memory of every computer, finds values that were never set
void LanSelfTest_onGameJoin(int returnType);
bool ShowPlaces_update(unsigned int frame); // option places, false: everything was shown
void ShowRepair_start(const struct Coord3D& place); // looks at this place from now on and takes pictures, for option harddesync with DEFINITIVE_SHOTS=<frame>
bool ShowRepair_update(unsigned int frame);
bool ShowDemo_update(unsigned int frame); // option demo, false: the film is over
bool ShowDemo_isSkipping();
int ShowDemo_getColor(bool isEnemy);
bool ShowDrive_update(unsigned int frame); // option drive, false: the course is over
bool ShowObject_update(unsigned int frame); // option show, false: everything was shown
bool ShowMenus_update(unsigned int milliseconds, const char* map); // role menus with the maps "all", "weak" and "defaults"
bool ShowEffects_update(unsigned int frame, const char* wanted);
void ShowReplay_update(const char* wanted); // DEFINITIVE_REPLAY_SHOTS, pictures of a recorded match
void ShowReplay_watch(const char* part); // DEFINITIVE_REPLAY_WATCH, states of a building in a recorded match
void ShowEffects_battle(unsigned int frame); // option battle
bool ShowInterface_update(unsigned int frame, int side); // option interface, false: everything was shown
