// Definitive Edition: A film of a scene of ShowDemo.cpp. Every picture is one fixed step of the match, however long it takes to draw, and the
// sound is calculated in the same steps. The pictures go to another program (ffmpeg), the sound into a file.
//   DEFINITIVE_FILM=<command line>, %w and %h become the size of the picture, it gets the raw pictures (BGRA, 60 for each second) at its standard input
//   DEFINITIVE_FILM_SOUND=<file>, 48000 Hz, two channels, 32 bit floating point without a header
#pragma once

bool ShowFilm_isWanted();
bool ShowFilm_isOn();                  // from the building of the scene on
float ShowFilm_getStep();              // seconds of the match between two pictures
void ShowFilm_onPicture();             // another picture was drawn
bool ShowFilm_takeLogicFrame();        // is the next logic frame due?
bool ShowFilm_getGround(float& height); // the camera does not follow every bump
bool ShowFilm_takesPixels();           // the next screenshot belongs to the film
void ShowFilm_addPixels(const void* pixels, int pitch, int width, int height);
int ShowFilm_getSoundFrames();         // how much sound belongs to this picture
void ShowFilm_addSound(const float* samples, int numFrames);

// for ShowDemo.cpp
void ShowFilm_start();
void ShowFilm_setSpeed(float speed);   // 1, 0.5, 0.25: slow motion
void ShowFilm_setGround(float height);
void ShowFilm_run(bool isRunning);
void ShowFilm_takePicture();
int ShowFilm_end();                    // number of pictures
