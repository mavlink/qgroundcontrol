// Flight-path ribbon expansion: each centerline vertex carries the unit 3D
// directions of the segments into and out of its point (NORMAL and TANGENT,
// the same at an end of a line) and a side flag (UV0.x). Expand across the
// view (billboarding) so the ribbon faces the camera for any segment
// orientation, including vertical climbs, which a fixed horizontal expansion
// would render edge-on and invisible. Half the line width is converted from
// pixels to scene units at this vertex's distance from the camera so the
// width stays constant on screen. UV0.y is the highlight flag (see
// FlightPathGeometry).
VARYING float vHighlight;
VARYING vec2 vSide;

void MAIN()
{
    vHighlight = UV0.y;
    vec3 worldCenter = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    vec3 viewVec = worldCenter - CAMERA_POSITION;
    float dist = length(viewVec);
    // The side and 1, both in proportion to the width here: along a segment
    // that leads away from the camera only their ratio is the place across
    // the ribbon, as the ribbon is wider in the scene the farther it is away
    vSide = vec2(UV0.x, 1.0) * dist;
    float unitsPerPixel = screenFactor * dist;
    // Model-space directions transform with the model matrix (this also
    // flattens vertical ones along with the terrain in 2D mode). Across a
    // segment is perpendicular to it and to the view.
    vec3 viewDir = viewVec / max(dist, 1e-6);
    vec3 acrossIn = cross((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz, viewDir);
    vec3 acrossOut = cross((MODEL_MATRIX * vec4(TANGENT, 0.0)).xyz, viewDir);
    float inLen = length(acrossIn);
    float outLen = length(acrossOut);
    // Degenerate (segment seen end-on or flattened to a point): the other
    // segment's stands in, or the camera's right vector when both are
    vec3 cameraRight = vec3(VIEW_MATRIX[0][0], VIEW_MATRIX[1][0], VIEW_MATRIX[2][0]);
    vec3 unitIn = (inLen > 1e-4) ? (acrossIn / inLen) : ((outLen > 1e-4) ? (acrossOut / outLen) : cameraRight);
    vec3 unitOut = (outLen > 1e-4) ? (acrossOut / outLen) : unitIn;
    // The pair is shared by both segments. Set out along the direction
    // between theirs, it is longer by as much as that is narrower across
    // each, which keeps the line's width through the bend as it is seen: a
    // climb seen from above has no bend. The widening is capped, so a bend
    // back on itself narrows instead of reaching far beyond the point.
    vec3 between = unitIn + unitOut;
    float betweenLen = length(between);
    vec3 sideDir = unitOut;
    float widen = 1.0;
    if (betweenLen > 1e-4) {
        sideDir = between / betweenLen;
        widen = min(1.0 / max(dot(sideDir, unitOut), 1e-4), 4.0);
    }
    vec3 worldPos = worldCenter + (sideDir * (UV0.x * 0.5 * lineWidth * unitsPerPixel * widen));
    // Scaling view-space position leaves the screen position unchanged but
    // shrinks depth: in 2D mode (depthPull > 0) this defeats the depth test
    // against the flattened terrain, which keeps a residual height above the
    // fully flattened path.
    vec4 viewPos = VIEW_MATRIX * vec4(worldPos, 1.0);
    // highlightPull does the same to the first highlight alone, which then
    // shows through the terrain.
    float firstHighlight = clamp(1.0 - abs(UV0.y - 1.0), 0.0, 1.0);
    viewPos.xyz *= 1.0 - max(depthPull, highlightPull * firstHighlight);
    POSITION = PROJECTION_MATRIX * viewPos;
}
