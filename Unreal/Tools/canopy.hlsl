// Opaque glazing with a cabin behind it. Refract the eye ray into the hull
// and shade two depths, so frames and consoles slide under the reflections.
float3 n = normalize(HullN);
float3 v = -normalize(HullEye);
float facing = saturate(-dot(v,n));
float3 r = refract(v,n,.70);
float sink = max(.3,-dot(r,n));
float3 close = P + r*Depth*.42/sink;
float3 deep = P + r*Depth/sink;

// Hoops brace the shell. A darker aisle runs between two consoles.
float pitch = Depth*2.1;
float hoop = 1.-smoothstep(.07,.13,abs(frac(deep.x/pitch)-.5));
float shelf = smoothstep(Depth*.35,Depth*.8,abs(deep.y));
float3 cabin = Tint.rgb*(.05+.09*shelf+.20*hoop);
cabin *= .35+.65*facing;

// A few instruments line the consoles. A shallow sensor lens has none.
float2 bay = close.xy/(Depth*float2(.62,.30));
float2 id = floor(bay);
float key = frac(52.98*frac(dot(id,float2(.06711,.005837))));
float2 local = abs(frac(bay)-.5);
float pixel = max(length(ddx(bay)),length(ddy(bay)));
float lamp = (1.-smoothstep(.10,.18+.5*pixel,local.x))*(1.-smoothstep(.04,.10+.5*pixel,local.y));
lamp *= step(.90,key)*shelf*step(10.,Depth)*(1.-smoothstep(.35,.9,pixel));
float3 glow = lerp(float3(.12,.62,.86),float3(1.,.46,.12),step(.97,key))*lamp*.5;
// The atlas paints status bars on the panes. Their linear green is about .095,
// the brightest pane stays under .045. Keep the exported strength.
float mark = smoothstep(.05,.085,Paint.g);
glow += Paint*mark*1.25;

// A rubber gasket seats the pane. Its bead catches a hairline of light.
float edge = min(Edge.x,Edge.y);
float width = max(.05,.75*max(length(ddx(P)),length(ddy(P))));
float seal = saturate(.5+(Seal-edge)/width);
Seated = seal;
float3 base = lerp(Tint.rgb*.16,float3(.012,.013,.015),seal);
Inside = (cabin+glow)*(1.-seal)*saturate(Part.r*1.3)*(1.-pow(1.-facing,4.));
return base;
