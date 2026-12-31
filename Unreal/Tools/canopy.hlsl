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
float3 cabin = Tint.rgb*(.10+.20*shelf+.42*hoop);
cabin *= .35+.65*facing;

// Small instruments on the nearer plane, never on every bay.
float2 bay = close.xy/(Depth*float2(.34,.21));
float2 id = floor(bay);
float key = frac(52.98*frac(dot(id,float2(.06711,.005837))));
float2 local = abs(frac(bay)-.5);
float pixel = max(length(ddx(bay)),length(ddy(bay)));
float lamp = (1.-smoothstep(.10,.18+.5*pixel,local.x))*(1.-smoothstep(.04,.10+.5*pixel,local.y));
lamp *= step(.80,key)*(1.-smoothstep(.35,.9,pixel));
float3 glow = lerp(float3(.12,.62,.86),float3(1.,.46,.12),step(.93,key))*lamp*.85;
// The atlas paints status bars on the panes. Read them as projected symbols.
float mark = smoothstep(.16,.42,max(Paint.g,Paint.b));
glow += Paint*mark*.62;

// A rubber gasket seats the pane. Its bead catches a hairline of light.
float edge = min(Edge.x,Edge.y);
float width = max(.05,.75*max(length(ddx(P)),length(ddy(P))));
float seal = saturate(.5+(Seal-edge)/width);
Seated = seal;
float3 base = lerp(Tint.rgb*.16,float3(.012,.013,.015),seal);
Inside = (cabin+glow)*(1.-seal)*saturate(Part.r*1.3)*(1.-pow(1.-facing,4.));
return base;
