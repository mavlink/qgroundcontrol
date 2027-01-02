VARYING float vHighlight;
VARYING vec2 vSide;

void MAIN()
{
    // Open along the middle, for a ribbon on both sides of another one
    if ((abs(vSide.x) * lineWidth) < (vSide.y * innerWidth)) {
        discard;
    }
    vec3 highlighted = mix(pathColor.rgb, highlightColor.rgb, clamp(vHighlight, 0.0, 1.0));
    vec3 linearColor = clamp(mix(highlighted, secondHighlightColor.rgb, clamp(vHighlight - 1.0, 0.0, 1.0)), 0.0, 1.0);
    // Unshaded output skips the scene tonemap, so re-encode the linearized QML colors to sRGB here
    vec3 srgb = mix(linearColor * 12.92, 1.055 * pow(linearColor, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, linearColor));
    // Only blended when the item is dimmed, see the material's blend factors
    FRAGCOLOR = vec4(srgb, pathOpacity);
}
