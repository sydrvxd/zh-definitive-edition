// Definitive Edition: relief pictures "<texture>_nrm" with the normals and the gloss of a texture, and
// "<texture>_mat" with the numbers of the materials, which say what fine detail is seen near the camera.
#pragma once

class TextureClass;

/// Looks for the relief that belongs to the name and gives it to the texture. Without such a file the texture is drawn as before.
/// Textures in the colour of a player have another name than their file, so the name is given here.
void Attach_Relief(TextureClass * texture, const char * name);

/// Loads Art\\Ground\\detail<number>.dds, the detail pictures that ground and objects share, unless the graphics card has them already.
bool Load_Fine_Details();
