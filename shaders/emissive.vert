#version 120
// Things that give off light (rEmissive): placed exactly as the fixed-function
// drawing places them, so they meet the rest of the scene in depth as before.

varying vec4 v_colour;

void main()
{
    // The colour as the fixed-function drawing takes it: 0 to 1. A player's
    // colour can be far over 1 (COLOR_B 2000 is 133 times full blue), and a
    // shader is handed it as it is: an explosion in it went into the scene
    // hundreds of times white and out of the glow's range (65504) as
    // infinity, which the glow's chain spread over the screen in blobs.
    v_colour = clamp( gl_Color, 0.0, 1.0 );
    gl_Position = ftransform();
}
