// World only. Pass the warped source UV and the original bilinear RGB before
// SrgbToLinear. The blitter binds the back buffer with a linear clamp sampler.
float3 sharpenEye(float2 uv, float3 source)
{
    // Integer source offsets preserve subpixel phase under the eye warp.
    float3 l = gTex.SampleLevel(gSmp, uv, 0, int2(-1, 0)).rgb;
    float3 r = gTex.SampleLevel(gSmp, uv, 0, int2( 1, 0)).rgb;
    float3 t = gTex.SampleLevel(gSmp, uv, 0, int2( 0,-1)).rgb;
    float3 b = gTex.SampleLevel(gSmp, uv, 0, int2( 0, 1)).rgb;
    float3 lo = min(source, min(min(l,r), min(t,b)));
    float3 hi = max(source, max(max(l,r), max(t,b)));
    float3 span = hi - lo;
    float contrast = max(span.r, max(span.g, span.b));

    // Fade out near quantization noise and high-contrast text or silhouettes.
    // One gain for RGB, with a per-channel cap in the stored colour space.
    const float noiseFloor = 0.012;
    const float edgeStop = 0.50;
    const float strength = 0.40;
    const float maxChange = 0.015;
    float gain = strength * saturate((contrast - noiseFloor) * 20.0)
                          * saturate((edgeStop - contrast) * 4.0);
    // An incomplete neighbourhood at the texture edge biases even a ramp.
    uint width, height;
    gTex.GetDimensions(width, height);
    float2 border = min(uv, 1.0 - uv) * float2(width, height);
    gain *= saturate(min(border.x, border.y) - 1.5);
    float3 detail = source - 0.25 * ((l+r) + (t+b));
    float3 delta = clamp(gain * detail, -maxChange, maxChange);
    // Retain some headroom at either extreme to soften changes as
    // a bilinear sample moves towards the peak of a fine line.
    const float approach = 0.75;
    return source + clamp(delta, approach * (lo-source), approach * (hi-source));
}
