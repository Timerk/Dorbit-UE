// Finishes for the modules in facilities.py. UV0 is metres along each part, the
// paint's alpha is a finish number and UV1 holds baked exposure and chamfers.
// One finish covers whole faces, so only its own branch runs.
int kind = int(Tag*16.);
float2 m = UV, dx = ddx(UV), dy = ddy(UV);
float reach = max(length(dx),length(dy));
float3 paint = Paint*Paint*lerp(.93,1.07,Seed);
float open = saturate(Baked.x), edge = Baked.y, shut = 1.-open;
// Stains are soft, so one plain mip each will do.
float2 stains; Weather.GetDimensions(stains.x,stains.y);
float texel = log2(max(reach*stains.x,1e-6));
float4 cloud = Texture2DSampleLevel(Weather,WeatherSampler,m/31.,max(0.,texel-4.95));
float4 grain = Texture2DSampleLevel(Weather,WeatherSampler,m/float2(5.7,17.),max(0.,texel-3.));
float3 steel = float3(.40,.41,.43), soil = float3(.047,.040,.034);
float3 color = paint;
float tone = 1.;
Metal = 0.; Rough = .5; Open = open; Glow = 0.; Bump = float3(0,0,1);
float streak = smoothstep(.42,.85,grain.g*.62 + cloud.r*.42);
float grime = saturate(shut*1.05 + streak*.42 - .12);
float chip = smoothstep(.60,.74,grain.a*.55 + cloud.r*.25 + edge*.42)*saturate(.25+edge);

[branch] if (kind <= 2)
{
    // Fitted plates from the dock atlas: clean hull, busy service bays or decking.
    float2 pitch = kind==2 ? float2(3.2,4.2) : float2(6.8,5.1);
    float2 grid = m/pitch, cell = floor(grid), local = frac(grid);
    float3 h = frac(cell.xyx*float3(.1031,.11369,.13787));
    h += dot(h,h.yzx+19.19);
    float2 id = frac((h.xx+h.yz)*h.zy);
    float2 uv = (floor(4.*id) + .008 + local*.984)*.25;
    uv.y = (uv.y + (kind==0 ? 0. : kind==1 ? 1. : 2.))/3.;
    float2 gx = dx/(pitch*float2(4.,12.)), gy = dy/(pitch*float2(4.,12.));
    float4 mask = Texture2DSampleGrad(Atlas,AtlasSampler,uv,gx,gy);
    float2 relief = 0.;
    [branch] if (reach < .45)
        relief = (Texture2DSampleGrad(Relief,ReliefSampler,uv,gx,gy).ag*2.-1.)*(1.-smoothstep(.25,.45,reach));
    float2 rim = min(local,1.-local)*pitch;
    float seam = (1.-smoothstep(.01,.05+reach,min(rim.x,rim.y)))*(1.-smoothstep(.08,.55,reach));
    tone = (.74+.36*mask.g)*(.5+.5*mask.r)*(.93+.12*id.x)*(1.-.45*seam);
    tone *= 1.-.3*mask.b*cloud.r;
    float bare = saturate(mask.a*.4 + chip);
    color = lerp(paint*tone, steel*(.55+.5*grain.b), bare);
    Metal = lerp(.12,.95,bare);
    Rough = lerp(.44+.16*cloud.r+.10*(1.-mask.g), .34, bare);
    Bump = float3(relief*.8*(1.-seam),1.);
}
else [branch] if (kind == 3 || kind == 4)
{
    // Rolled steel and lacquered copper. Rust or verdigris gathers out of the wind.
    float brush = lerp(grain.b,.5,smoothstep(.02,.3,reach));
    tone = .72+.42*brush;
    float bloom = smoothstep(.34,.86,cloud.r*.62+grain.r*.3+shut*.55);
    Metal = lerp(.92,.15,bloom*.85);
    Rough = lerp(.27+.22*brush,.74,bloom);
    color = lerp(paint*tone, kind==3 ? float3(.115,.052,.026) : float3(.085,.20,.155), bloom*(kind==3 ? .55 : .62));
    color = lerp(color, kind==3 ? steel*1.2 : float3(.86,.50,.30), edge*.55*(1.-bloom));
}
else [branch] if (kind == 5 || kind == 6)
{
    // Rooms behind glass. Trace a box for each cabin, or stacked leaves for a garden.
    float3 eye = TransformWorldVectorToTangent(Parameters.TangentToWorld,Parameters.CameraVector);
    float2 slope = -eye.xy/max(eye.z,.16);
    float2 size = kind==5 ? float2(5.4,3.1) : float2(9.6,1e4);
    float2 cell = floor(m/size), at = m - cell*size;
    float3 h = frac((cell.xyx+Seed*37.)*float3(.1031,.11369,.13787));
    h += dot(h,h.yzx+19.19);
    float2 id = frac((h.xx+h.yz)*h.zy);
    float3 inside;
    if (kind == 5)
    {
        float deep = 4.6;
        float2 wall = float2(slope.x>0. ? size.x-at.x : -at.x, slope.y>0. ? size.y-at.y : -at.y)/(slope + (step(0.,slope)*2.-1.)*1e-3);
        float z = min(deep,min(wall.x,wall.y));
        float2 hit = at + slope*z;
        bool back = z >= deep-.001, roof = !back && wall.y < wall.x && slope.y > 0.;
        float gear = step(hit.y, .5+1.7*frac(sin(floor(hit.x/.9)+id.x*61.)*43.7));
        float shape = back ? lerp(.8,.20,gear) : roof ? .55 : wall.y < wall.x ? .18 : .5;
        float strip = roof ? step(abs(z-2.1),.75)*step(abs(hit.x-size.x*.5),1.7)*5. : 0.;
        // Not everyone is home, and some cabins keep a cooler lamp.
        float on = step(id.x,.64)*lerp(.45,1.25,id.y);
        float3 lamp = lerp(paint,paint.bgr*float3(.8,.95,1.),step(.82,frac(id.y*7.3)));
        inside = lamp*on*lerp((shape/(1.+.16*z)+strip)*.95, .46, smoothstep(.28,1.1,reach)) + paint*.012;
    }
    else
    {
        // Vines on the glass, beds behind them and the grow lamps further in.
        float3 sum = 0.; float rest = 1.;
        for (int i=0;i<3;++i)
        {
            float z = .35+1.9*i;
            float2 q = (m+slope*z+i*float2(17.3,5.1))/(4.6+2.2*i);
            float4 leaf = Texture2DSampleLevel(Weather,WeatherSampler,q,max(0.,texel-log2(4.6+2.2*i)));
            float mass = leaf.r*.72+leaf.a*.36+.09*sin(m.x*.41+i*2.);
            float cover = smoothstep(.50-.03*i,.62-.03*i,mass);
            float3 green = lerp(float3(.018,.075,.020),paint*lerp(float3(.45,.62,.5),float3(1.1,.72,.4),id.x*id.x),
                saturate(leaf.b*.8+leaf.r*.5-.35));
            sum += rest*cover*green*(.55+.42*i);
            rest *= 1.-cover*.94;
        }
        // Deep in the planting only a little lamplight gets back out.
        float lamp = smoothstep(.72,.9,1.-abs(frac(m.y/6.4+slope.y*.6)*2.-1.))*(1.-smoothstep(.15,.7,reach));
        inside = sum + rest*(paint*float3(.20,.24,.20)*(.35+.5*id.y+.7*cloud.r) + float3(1.,.63,.27)*.55*lamp);
    }
    // Seals and glazing bars. The bars merge into the pane at range.
    float2 bay = kind==5 ? float2(1.8,3.1) : float2(2.4,3.2);
    float2 bar = (.5-abs(frac(m/bay)-.5))*bay;
    float mullion = 1.-smoothstep(.05,.09+reach,min(bar.x,bar.y));
    mullion *= 1.-smoothstep(.2,1.3,reach)*.8;
    color = lerp(float3(.012,.016,.018),float3(.07,.075,.08),mullion);
    Rough = lerp(.07+.12*cloud.r,.5,mullion);
    Glow = inside*(kind==5 ? 1.55 : 1.15)*(1.-mullion*.93)*lerp(.72,1.,cloud.g);
    Open = lerp(open,1.,.5);
    grime *= .25;
}
else [branch] if (kind == 7)
{
    Glow = paint*7.5*lerp(.8,1.1,Seed);
    color = paint*.2;
    grime = 0.;
}
else [branch] if (kind == 8)
{
    float turn = (m.x+m.y)/3.4, wide = max(fwidth(turn),.012);
    float stripe = smoothstep(.25-wide,.25+wide,abs(frac(turn)-.5));
    stripe = lerp(stripe,.5,smoothstep(.3,.9,wide));
    float bare = smoothstep(.50,.66,grain.a*.5+cloud.r*.35+edge*.35);
    color = lerp(lerp(paint,float3(.018,.019,.021),stripe),steel*.5,bare*.8);
    Metal = bare*.7; Rough = .52;
}
else [branch] if (kind == 9)
{
    float fin = frac(m.x/.85), fade = 1.-smoothstep(.12,.45,reach);
    float ridge = lerp(.62,smoothstep(.08,.30,min(fin,1.-fin)),fade);
    color = paint*(.24+.86*ridge)*(.8+.3*grain.b);
    Metal = .75; Rough = .40+.2*cloud.r; Open = open*lerp(.45,1.,ridge);
    Bump = float3((fin>.5 ? 1. : -1.)*(1.-smoothstep(.16,.4,min(fin,1.-fin)))*.7*fade,0,1);
}
else [branch] if (kind == 10)
{
    // Fired glaze over a pale body. Light carries some way into the rim.
    // Laid in courses of tile, each fired a little differently.
    float2 tile = float2(2.6,5.2), slot = m/tile;
    slot.x += .5*frac(floor(slot.y)*.5)*2.;
    float2 pick = floor(slot), gap = min(frac(slot),1.-frac(slot))*tile;
    float fired = frac(sin(dot(pick,float2(12.9898,78.233))+Seed*9.)*43758.5);
    float close = 1.-smoothstep(.15,.9,reach);
    float joint = (1.-smoothstep(.03,.08+reach,min(gap.x,gap.y)))*close;
    float craze = smoothstep(.55,.8,grain.a*.7+cloud.r*.3);
    float3 eye = TransformWorldVectorToTangent(Parameters.TangentToWorld,Parameters.CameraVector);
    float rim = pow(1.-saturate(eye.z),2.2);
    color = lerp(paint*(.62+.36*cloud.r+.34*fired*close+.17*(1.-close)),float3(.42,.44,.43),saturate(edge*.6+craze*.16));
    color *= 1.-.6*joint;
    Rough = lerp(.15+.16*grain.g+.12*fired*close+.25*craze*edge,.7,joint);
    Glow = paint*(.035+.20*rim)*(.5+cloud.r)*open;
    grime *= .45;
}
else [branch] if (kind == 11)
{
    // Heat colours run along the bell from straw to blue, under soot.
    float t = m.y*.19+cloud.r*1.1;
    float3 heat = .5+.5*cos(6.2832*(t+float3(.02,.16,.34)));
    color = paint*(.55+.5*grain.b)*lerp(1.,heat*1.5,.38);
    color = lerp(color,float3(.022,.02,.019),saturate(streak*.55+shut*.6));
    Metal = .82; Rough = .36+.3*cloud.r;
    grime *= .4;
}
else
{
    color = paint*(.7+.5*grain.b);
    Rough = .82; grime *= .5;
}

float3 dirt = kind==4 || kind==10 ? soil*float3(.8,1.05,.95) : soil;
color = lerp(color, dirt*(.7+.6*cloud.r), grime*.62);
Rough = clamp(lerp(Rough,.86,grime*.6),.06,.95);
Metal *= 1.-.75*grime;
Open *= lerp(1.,.82,streak);
Bump = normalize(Bump);
return max(color,0.);
