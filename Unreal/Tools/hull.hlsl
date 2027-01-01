// One finish for every opaque ship section, in unscaled hull centimetres.
// Edge holds exact distances to the two nearest exposed chamfers, Part the
// baked sky exposure and a tone per plate. See DorbitHullBake.cpp.
//   Body    metalness, roughness, brushed grain, woven grain
//   Age     wear reach in cm, grime, heat response, tone between plates
//   Core    colour under the coat, metalness of that layer
//   Primer  colour of the undercoat ring, width relative to the chip
float3 dx = ddx(P), dy = ddy(P);
float3 face = abs(cross(dx,dy));
float2 st = face.z>max(face.x,face.y) ? P.xy : (face.y>face.x ? P.xz : P.yz);
float pixel = max(.01,max(length(dx),length(dy)));

float4 broad = Texture2DSample(Weather,WeatherSampler,st/float2(410.,290.)+Part.g*3.7);
float4 grit = Texture2DSample(Weather,WeatherSampler,st/float2(71.,53.)+Part.g*1.9);
// The streaks in the map run down V. Turn them to follow the hull fore and aft.
float4 flow = Texture2DSample(Weather,WeatherSampler,float2(st.y/118.,st.x/690.)+Part.g*2.3);
float4 grain = Texture2DSample(Weather,WeatherSampler,float2(st.y/21.,st.x/240.));

float open = saturate(Part.r*1.12) * lerp(1.,Packed.r,.6);
float cavity = 1.-open;
float tint = (Part.g-.5)*2.;

// Drive outlets, forward from the lip. Scale lengths from each port's radius.
float heat = 0.;
float4 ports[4] = {PortA,PortB,PortC,PortD};
[unroll] for (int i=0; i<4; i++)
{
    float radius = max(ports[i].w,.01);
    float ahead = max(0.,P.x-ports[i].x-radius*.25);
    float away = length(P.yz-ports[i].yz);
    heat = max(heat,exp2(-ahead/(radius*1.25)) * (1.-smoothstep(radius*1.5,radius*3.4,away)) * step(.02,ports[i].w));
}
heat = saturate(heat + (grit.r-.5)*.28*heat);

// Most seams stay sound. Wear collects where the broad mask and the plate's
// own history agree, then breaks up along the chamfer.
float edge = min(Edge.x,Edge.y);
float history = smoothstep(.46,.92,.62*broad.r+.38*Part.g+.16*heat);
float reach = Age.x*(.04+history*(.18+2.3*grit.r*grit.r)) * lerp(.55,1.,open);
float soft = max(pixel*.75,.05);
// Integrate a chip narrower than the pixel instead of letting it shimmer.
float chip = saturate(.5+(reach-edge)/soft) * saturate(reach*1.7/soft);
float ring = saturate(.5+(reach*Primer.w+.12*Age.x*history-edge)/soft) * saturate(reach*2.4/soft);
float scuff = grit.a * history * saturate(1.-edge/(4.5*Age.x+.01)) * (1.-smoothstep(.5,2.4,pixel));
chip = saturate(chip+.5*scuff) * step(.001,Age.x);
ring = saturate(max(ring,scuff) * step(.001,Age.x));

float3 tone = Paint*Coat;
tone *= 1.+Age.w*tint+.10*Age.w*(broad.r-.5);
float metal = Body.x, rough = lerp(Body.y,saturate(Packed.g),.28);
rough += .11*(broad.r-.5)+.05*tint;

// Rolled and turned metal. Vary the grain, not the average reflectance.
float brush = (grain.b-.5)*Body.z;
tone *= 1.+.34*brush;
rough += .34*brush;
// A two by two twill, gone before its threads reach the pixel grid.
float2 thread = st/1.35;
float twill = step(.5,frac((floor(thread.x)+floor(thread.y))*.25+.125));
twill = (twill-.5)*Body.w*(1.-smoothstep(.12,.55,pixel));
tone *= 1.+.42*twill;
rough += .20*twill;

// Dust and coolant settle in joints and trail aft from them.
float trail = smoothstep(.34,.82,flow.g)*(.3+.7*history);
float dirt = Age.y*saturate(smoothstep(.10,.68,cavity+.22*(grit.r-.5)) + .34*trail);
tone *= 1.-dirt*(.42+.26*cavity);
rough = lerp(rough,.74,.55*dirt);
metal *= 1.-.45*dirt;

float3 primer = Primer.rgb*(.8+.4*grit.b);
float3 bare = Core.rgb*(.86+.28*grain.b);
tone = lerp(tone,primer,ring*(1.-chip)*step(.01,Primer.w));
metal = lerp(metal,0.,ring*(1.-chip)*step(.01,Primer.w));
rough = lerp(rough,.62,ring*(1.-chip)*step(.01,Primer.w));
tone = lerp(tone,bare,chip);
metal = lerp(metal,Core.w,chip);
rough = lerp(rough,lerp(.55,.27,Core.w)+.1*(grit.r-.5),chip);

// Oxide colours run from straw through violet to blue towards the outlet.
float warm = heat*Age.z;
float3 oxide = lerp(float3(1.,1.,1.),float3(1.,.76,.43),smoothstep(.06,.25,warm));
oxide = lerp(oxide,float3(.74,.44,.40),smoothstep(.25,.44,warm));
oxide = lerp(oxide,float3(.43,.38,.72),smoothstep(.44,.62,warm));
oxide = lerp(oxide,float3(.34,.50,.76),smoothstep(.62,.80,warm));
oxide = lerp(oxide,float3(.33,.33,.35),smoothstep(.84,1.,warm));
tone *= lerp(float3(1.,1.,1.),oxide,metal);
// Coatings and composite scorch instead.
float scorch = warm*(1.-metal)*smoothstep(.25,.9,heat+.35*(flow.g-.3));
tone = lerp(tone,float3(.021,.019,.018),.78*scorch);
rough = lerp(rough,.72,.7*scorch);

Metal = saturate(metal);
Rough = clamp(rough,.13,.92);
Open = open;
Worn = chip;
// The coat has a thickness. Cut chips and cavities stay in centimetres.
Relief = (-.045*ring-.03*chip)*(1.-smoothstep(.15,.9,pixel));
return max(tone,.002)*lerp(.62,1.,open);
