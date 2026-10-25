#version 120
// One step down the glow's chain: half the size, softened. The dual filter's
// downsample (Marius Bjorge, SIGGRAPH 2015): the middle four times and the
// four corners once, each a bilinear read of four texels.
//
// The first step reads the scene, which holds display values: they are taken
// to light, and only what is brighter than the threshold goes on, with a soft
// knee so that the glow fades in instead of switching on.

uniform sampler2D u_source;
uniform vec2 u_texel;       // one texel of the source
uniform vec4 u_bounds;      // where the source may be read: lowest xy, highest zw
uniform float u_prefilter;  // 1 for the first step
uniform float u_threshold;  // in light, 1 being white
uniform float u_knee;
uniform float u_gamma;

varying vec2 v_uv;

// The most light one pixel brings into the glow: far over anything the
// scene's own glows give (an explosion at RCL_GLOW_EXPLOSION 64 is 64), so
// none of them looks any different, and far under what the chain's floats
// hold (65024 packed, 65504 half), so no pixel can overflow them and spread
// as infinity through every level. Not a number counts as nothing.
const float most = 64.0;

vec3 Sane( vec3 c )
{
    c = mix( c, vec3( 0.0 ), vec3( notEqual( c, c ) ) );
    return clamp( c, 0.0, most );
}

vec3 Fetch( vec2 uv )
{
    vec3 c = texture2D( u_source, clamp( uv, u_bounds.xy, u_bounds.zw ) ).rgb;
    if ( u_prefilter > 0.5 )
    {
        c = Sane( pow( Sane( c ), vec3( u_gamma ) ) );
        float bright = max( c.r, max( c.g, c.b ) );
        float soft = clamp( bright - u_threshold + u_knee, 0.0, 2.0 * u_knee );
        soft = soft * soft / ( 4.0 * u_knee + 0.0001 );
        c *= max( soft, bright - u_threshold ) / max( bright, 0.0001 );
    }
    return c;
}

void main()
{
    vec3 sum = Fetch( v_uv ) * 4.0;
    sum += Fetch( v_uv + vec2( -u_texel.x, -u_texel.y ) );
    sum += Fetch( v_uv + vec2(  u_texel.x, -u_texel.y ) );
    sum += Fetch( v_uv + vec2( -u_texel.x,  u_texel.y ) );
    sum += Fetch( v_uv + vec2(  u_texel.x,  u_texel.y ) );
    gl_FragColor = vec4( sum * 0.125, 1.0 );
}
