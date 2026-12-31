// UE material Custom expression. Directions use X forward and Z up.
float3 ray = normalize(-ViewDir);
int region = (int)round(SectorId);
bool riftHole = region == 4;
bool pulsar = region == 6;
bool forge = region == 5;
bool giant = region == 7;
float3 scatter = region == 1 ? float3(1.,.60,.22) :
                 region == 2 ? float3(1.,.32,.14) :
                 region == 3 ? float3(.51,.56,.63) :
                 riftHole ? float3(.61,.19,1.) :
                 forge ? float3(1.,.23,.07) :
                 pulsar ? float3(.12,.95,.82) : float3(.16,.88,.61);

bool mining = region >= 1 && region <= 3;
float3 gasRay = ray;
if (mining)
{
    // Rotate the painting in world space. Bearing, elevation and roll
    // place bright fronts beside the approach and patrol directions.
    float3x3 frame;
    if (region == 1) // Outer Patrol (-167, -45, -159 degrees)
        frame = float3x3(-.688984,-.159064,-.707107,
                           .036900, .966656,-.253404,
                           .723837,-.200684,-.660141);
    else if (region == 2) // Debris Fields (65, -27, 155)
        frame = float3x3( .376556, .807526,-.453990,
                           .902479,-.209134, .376556,
                           .209134,-.551511,-.807526);
    else // Frontier (138, 47, 48)
        frame = float3x3(-.506824, .456346, .731354,
                          -.043835,-.860935, .506824,
                           .860935, .224811, .456346);
    gasRay = mul(frame,ray);
}

// Take the short longitude derivative across the panorama seam.
float2 pano = float2(atan2(gasRay.y,gasRay.x)*.15915494+.5,acos(clamp(gasRay.z,-1,1))*.31830989);
float2 dx = ddx(pano), dy = ddy(pano);
dx.x -= round(dx.x);
dy.x -= round(dy.x);
float3 sky;
float milky, veil;
[branch] if (mining)
{
    // Crossfade the overlapping ends of the painting without mirroring its ridges.
    float2 uv = float2(.02+.96*pano.x,pano.y);
    dx.x *= .96;
    dy.x *= .96;
    float3 face = Texture2DSampleGrad(Nebula,NebulaSampler,uv,dx,dy).rgb;
    float3 bank = Texture2DSampleLevel(Nebula,NebulaSampler,uv,4.6).rgb;
    float edge = min(pano.x,1.-pano.x);
    [branch] if (edge < .018)
    {
        uv.x += pano.x < .5 ? .96 : -.96;
        float blend = .5*(1.-smoothstep(0.,.018,edge));
        face = lerp(face,Texture2DSampleGrad(Nebula,NebulaSampler,uv,dx,dy).rgb,blend);
        bank = lerp(bank,Texture2DSampleLevel(Nebula,NebulaSampler,uv,4.6).rgb,blend);
    }
    // Blue carries the extended gas, green the hot fronts. Dark knots
    // in front of a bright bank absorb the light behind them.
    float gas = dot(face,float3(.09,.32,.59));
    float glow = dot(bank,float3(.09,.32,.59));
    // Break up the long soft edges in the painting. Project in world
    // space so the fine structure continues across the longitude wrap.
    float2 flow = gasRay.xy+gasRay.z*float2(.35,-.73);
    float curl = Texture2DSample(NoiseMap,NoiseMapSampler,flow*2.7+.26*glow).r-.5;
    float wisp = Texture2DSample(NoiseMap,NoiseMapSampler,flow.yx*9.3+.32*curl).r-.5;
    gas *= 1.+(.52*curl+.27*wisp)*(1.-.4*gas);
    float front = max(0.,gas-glow);
    veil = 1.-.86*smoothstep(.018,.245,glow-gas);
    milky = glow*.48;
    float body = gas*(.23+.72*gas)+glow*.15;
    float3 tint = region == 1 ? float3(.62,.27,.046) :
                  region == 2 ? float3(.47,.092,.047) : float3(.135,.084,.344);
    float3 rim = region == 1 ? float3(.47,.263,.077) :
                 region == 2 ? float3(.39,.149,.087) : float3(.173,.127,.326);
    float aim = max(ray.x,abs(dot(ray,float3(.49,-.706,.51))));
    float light = (1.-.76*smoothstep(.83,.988,aim))/(1.+.47*glow);
    float poles = smoothstep(0.,.06,min(pano.y,1.-pano.y));
    sky = float3(.0006,.0007,.0011)+(tint*body+rim*front)*light*poles*veil;
}
else
{
    float3 gas = Texture2DSampleGrad(Nebula, NebulaSampler, pano, dx, dy).rgb;
    // A tilted galactic plane. Use different projections for the luminous band
    // and its cold foreground dust, so no panorama seam cuts through the rift.
    float height = dot(ray,normalize(float3(.12,-.56,1.)));
    float2 p = float2(.89*ray.y+.44*ray.z-.26*ray.x,height);
    float warpX = Texture2DSample(NoiseMap,NoiseMapSampler,p*.55+.37).r-.5;
    float warpY = Texture2DSample(NoiseMap,NoiseMapSampler,p.yx*.72-.21).r-.5;
    float2 q = p+float2(warpX,warpY)*.18;
    float cloud = Texture2DSample(NoiseMap,NoiseMapSampler,q*1.4).r;
    float fold = Texture2DSample(NoiseMap,NoiseMapSampler,q.yx*3.1+.095*cloud).r;
    float tip = Texture2DSample(NoiseMap,NoiseMapSampler,q*7.3+.06*fold).r;
    float dust = Texture2DSample(NoiseMap,NoiseMapSampler,q.yx*17.+.049*tip).r;
    float grit = Texture2DSample(NoiseMap,NoiseMapSampler,q*43.+.035*dust).r;
    float density = dot(float4(cloud,fold,tip,dust),float4(.48,.27,.15,.07))+.03*grit;
    float ridge = height+.24*warpY+.088*(fold-.5)+.028*(tip-.5);
    milky = exp2(-9.*abs(ridge))*(.2+1.65*density);
    float rift = smoothstep(.28,.65,density)*exp2(-24.*abs(ridge-.02));
    veil = 1.-.94*rift;
    float hot = pow(saturate(density+.085),4.) * milky;
    float3 tint = lerp(float3(.008,.066,.115),float3(.113,.058,.049),smoothstep(.15,.62,ray.z+warpX*.7));
    sky = float3(.0015,.0029,.007) + gas*float3(.065,.067,.054);
    sky += tint * (milky*.57 + hot*2.7) + float3(.068,.123,.15)*hot*dust;
    sky = sky*veil + float3(.004,.006,.012)*rift;
    if (region != 0)
    {
        float haze = dot(sky,float3(.24,.58,.18));
        sky = lerp(sky,haze*(scatter*1.35+.08),.67);
    }
}

// Subpixel stars fade with the pixel footprint. Vary luminosity and temperature independently.
float footprint = max(length(ddx(ray)), length(ddy(ray)));
[unroll] for(int i=0; i<2; ++i)
{
    float freq = i == 0 ? 76 : 169;
    float3 cell = ray * freq;
    float3 h = frac(floor(cell) * float3(.1031,.1030,.0973));
    h += dot(h,h.yxz + 33.33);
    h = frac((h.xxy + h.yxx) * h.zyx);
    float d = length(frac(cell) - (.18 + .64*h));
    float size = max(.08, footprint*freq*.68);
    float glint = exp2(-3.8*d*d/(size*size)) * min(1.,.017/(size*size));
    float3 color = lerp(float3(.48,.74,1.),float3(1.,.71,.41),h.y);
    sky += glint * color * (.019+2.55*pow(h.x,21)) * (.63+milky)*veil;
    if (i==0)
        sky += color*exp2(-64.*d*d)*pow(h.x,65.)*.34*veil;
}

float3 sun = normalize(SunDirection.rgb);
float mu = saturate(dot(sun,ray));
float3 horizontal = normalize(cross(float3(0,0,1),sun));
float2 star = float2(dot(ray,horizontal), dot(ray,cross(sun,horizontal)));
float spoke = atan2(star.y,star.x);
float corona = .84 + .07*cos(17.*spoke) + .09*cos(43.*spoke+sin(23.*spoke));
// Frontier's cold sun keeps a tight halo so the violet gas stays violet.
bool frontier = region == 3;
float3 sunHue = frontier ? float3(.76,.88,1.) : float3(1.,.74,.47);
if (!riftHole && !pulsar) sky += sunHue * ((frontier ? .022 : .16)*pow(mu,8.) + corona*2.7*pow(mu,420.) +
        48.*smoothstep(.99989,.99993,mu) + .6*exp(-abs(star.y)*170.)*pow(mu,53.));

// The two open arenas have no colony or moon. Project onto the tangent
// plane of the distant primary so the landmark stays fixed when turning.
// These paths share the existing sky draw and only sample inside the disc.
[branch] if (riftHole || pulsar)
{
    float3 axis = normalize(PlanetOffset.rgb);
    float depth = dot(ray,axis);
    if (depth < .87) return sky;
    float3 right = normalize(cross(float3(0,0,1),axis));
    float3 up = cross(axis,right);
    float2 pos = float2(dot(ray,right),dot(ray,up)) / (depth*.046);
    float roll = riftHole ? .36 : -.42;
    float2 disc = float2(dot(pos,float2(cos(roll),sin(roll))),dot(pos,float2(-sin(roll),cos(roll))));
    float r = length(disc);
    float aa = max(.008,footprint/.046);
    if (riftHole)
    {
        // Vashar. Split the rear edge above and below the shadow to suggest
        // a lensed disc. Keep the centre opaque even against bright stars.
        float2 band = float2(disc.x,disc.y/.17);
        float orbit = length(band);
        float phase = atan2(band.y,band.x)*.15915494;
        float mip = max(0.,log2(aa*57.));
        float flow = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,
            float2(phase*3.+orbit*.16,orbit*.57),mip).r;
        float threads = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,
            float2(phase*5.+flow*.17,orbit*1.4),mip+.6).r;
        float arc = exp2(-9.*abs(r-1.66+.23*sign(disc.y))) * smoothstep(.1,.98,abs(disc.y));
        float annulus = smoothstep(1.05,1.52,orbit)*(1.-smoothstep(2.4,5.6,orbit));
        float doppler = clamp(1.-.18*disc.x,.31,1.7);
        float heat = (annulus*(.10+1.6*flow*flow+.39*threads)+arc*1.2)*doppler;
        float ring = exp2(-abs(r-1.185)/max(.019,aa*.9));
        float3 gasLight = lerp(float3(.29,.047,.79),float3(1.7,.64,.65),saturate(heat*.62));
        sky += gasLight*heat + float3(.18,.044,.41)*exp2(-1.6*abs(r-1.32));
        sky *= smoothstep(1.12-aa,1.12+aa,r);
        sky += float3(2.4,.74,2.1)*ring;
    }
    else
    {
        // Sylith. Two narrow polar outflows rise through an inclined ice
        // belt. Radial noise keeps the fine gaps attached to the rings.
        float orbit = length(float2(disc.x,disc.y*3.1));
        float gap = smoothstep(.86,1.3,orbit)*(1.-smoothstep(3.65,4.4,orbit));
        float ice = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,
            float2(.51*orbit,disc.x*.043),max(0.,log2(aa*46.))).r;
        float stripe = .5+.5*cos(24.*orbit+ice*4.);
        gap *= (.085+ice*ice+.4*stripe)*(1.-.86*exp2(-17.*abs(orbit-2.67)));
        float jet = abs(disc.x)/(.063+abs(disc.y)*.048);
        float stream = exp2(-jet*jet)*exp2(-abs(disc.y)*.7);
        float core = exp2(-9.*r*r);
        // Reserve white for the unresolved pulsar, keeping the belt and
        // outflows behind the silhouettes crossing them.
        sky += float3(.036,.24,.21)*(gap+exp2(-r*1.8)) +
               float3(.14,.49,.43)*stream + float3(1.,2.,1.8)*core*core*core;
    }
    return sky;
}

// Dusty lunar rock, with relief inferred from the mineral map.
float3 m = MoonOffset.rgb;
float mt = dot(m,ray);
float3 off = mt*ray-m;
if (mt>0. && dot(off,off)<78400.)
{
    float3 n = normalize(off - ray*sqrt(max(0.,78400.-dot(off,off))));
    float2 uv = float2(atan2(n.y,n.x)*.15915494,acos(clamp(n.z,-1,1))*.31830989);
    float3 ore = Texture2DSampleLevel(Moon,MoonSampler,uv,2.).rgb;
    float slope = dot(ore,float3(.3,.57,.13));
    float light = saturate(dot(n,sun)+.46*(slope-.16));
    sky = (.011+slope*.37)*(.036+light)*float3(1.,.91,.8) + float3(.003,.009,.021);
}

// Solve the ocean world's limb in the unscaled backdrop coordinate system.
float3 center = PlanetOffset.rgb;
float radius = 1300.;
float along = dot(center,ray);
float3 radial = along*ray - center;
float altitude = length(radial) - radius;
float dusk = smoothstep(-.21,.48,dot(radial/radius,sun));
float3 air = (region == 0 ? float3(.065,.42,.89) : scatter*.74) * (.042+dusk);
if (region == 1 || region == 2 || giant || forge) air *= .26;
if (along>0 && altitude<240.)
{
    if (altitude<0.)
    {
        float3 n = normalize(radial - ray*sqrt(max(0.,radius*radius-dot(radial,radial))));
        float2 uv = float2(.66 + atan2(n.y,n.x)*.15915494, acos(clamp(n.z,-1,1))*.31830989);
        float grazing = saturate(dot(n,-ray));
        float mip = max(0.,log2(max(.001,footprint * along * .18/max(.04,grazing))));
        [branch] if (region != 0)
        {
            // Use each sector's terrain seed for the shelves. Wrap at whole
            // turns and blend out the seam of the source mineral scan.
            float2 stoneUV = float2(frac(uv.x+.137*region),uv.y);
            float3 mineral = Texture2DSampleLevel(Moon,MoonSampler,stoneUV,mip).rgb;
            float edge = min(stoneUV.x,1.-stoneUV.x);
            float3 seam = Texture2DSampleLevel(Moon,MoonSampler,float2(1.-stoneUV.x,stoneUV.y),mip).rgb;
            mineral = lerp(mineral,seam,.5*(1.-smoothstep(0.,.018,edge)));
            if (forge)
            {
                // The scan contains two terraced mines at (.10,.58) and
                // (.90,.54). Blend in unworked crust over both on Korrath.
                float pit = length(float2(edge-.10,(stoneUV.y-.56)*.5));
                float3 crust = Texture2DSampleLevel(Moon,MoonSampler,stoneUV+float2(.35,0.),mip).rgb;
                mineral = lerp(crust,mineral,smoothstep(.058,.088,pit));
            }
            float relief = dot(mineral,float3(.3,.57,.13));
            float3 land = region == 1 ? float3(.61,.35,.15) :
                          region == 2 ? float3(.52,.17,.075) :
                          forge ? float3(.115,.034,.014) : float3(.43,.44,.47);
            float3 rock = land*(.18+relief*3.1);
            float field = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,uv*float2(12.,6.),mip+.8).r;
            float3 emission = 0.;
            if (giant)
            {
                // Last Light's inclined pole, single warm cyclone and double
                // aurora. Work in Godot axes for the storm's handedness.
                float3 d = float3(n.y,n.z,-n.x);
                float3 pole = normalize(float3(-.4,.9,.19));
                float3 eye = normalize(float3(.78,.25,.6));
                float3 east = normalize(cross(pole,eye));
                float2 vortex = float2(.62*dot(d,east),dot(d,cross(eye,east)));
                float r = length(vortex)+1.-smoothstep(.76,.94,dot(d,eye));
                float twist = 5.2*exp(-38.*r*r);
                float latitude = dot(pole,d)+sin(twist)*vortex.x+(cos(twist)-1.)*vortex.y;
                float2 stream = float2(dot(d,east),latitude);
                float billow = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,stream*float2(2.,5.),mip).r-.5;
                float eddy = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,stream*float2(8.,19.)+.45*billow,mip+.4).r-.5;
                float cirrus = Texture2DSampleLevel(Moon,MoonSampler,stream*float2(1.,3.)+.1*billow,mip).r;
                float y = latitude+.046*billow+.018*eddy+.024*cirrus;
                float belt = .5+.24*sin(y*23.)+.15*sin(y*58.+1.)+.07*sin(y*145.)+.2*eddy+.39*(cirrus-.5);
                rock = lerp(float3(.022,.086,.12),float3(.24,.55,.43),smoothstep(.2,.73,belt));
                rock = lerp(rock,float3(.94,.8,.49),smoothstep(.65,.93,belt));
                float wall = r+.012*eddy;
                rock = lerp(rock,float3(.87,.4,.12)*(.44+belt),1.-smoothstep(.046,.073,wall));
                rock += float3(.57,.44,.21)*exp(-7056.*(wall-.073)*(wall-.073));
                float2 oval = (latitude+.77+billow*.056+eddy*.015+float2(0.,.052))*float2(59.,94.);
                float curtain = dot(exp(-oval*oval),float2(1.,.6));
                emission = float3(.06,.88,.53)*curtain*(.33+cirrus)*(1.-smoothstep(-.15,.8,dot(n,sun)));
            }
            else if (forge)
            {
                // Korrath. A scorched breach, with glowing fissures running
                // through the crust. Convert Godot's breach to UE axes.
                float crater = length(n-normalize(float3(-.725,-.62,.30)));
                float basin = 1.-smoothstep(.24,.51,crater+.18*(field-.5));
                float cracks = exp2(-115.*abs(field-.54+.096*(relief-.16)));
                float lava = (.27+field*field*2.7)*(.48+relief*3.);
                rock *= 1.-.81*basin;
                // Compress the broad heat bloom separately from the thin seams.
                // Keep the bloom dark enough for a copper Husk to cross it.
                emission = float3(.095,.013,.001)*basin*lava/(1.+.82*lava)
                         + float3(.98,.19,.018)*cracks*(.56+relief);
            }
            else
            {
                // Outer Patrol, Debris Fields and Frontier. The last quarry
                // faces the arrival gate, a quarter turn from the others.
                float2 site = region==3 ? n.xz : n.yz;
                float facing = region==3 ? n.y : -n.x;
                float2 bed = stoneUV*float2(9.,5.)+region*2.3;
                float shelf = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,bed,mip).r;
                float pit = length((site-float2(-.12,.08))*float2(1.,1.4));
                pit *= 1.+.14*(field-.5)+.10*(shelf-.5);
                float pixel = footprint*along/radius/max(.1,grazing);
                float cut = (1.-smoothstep(.11,.125,pit))*step(0.,facing)*(region==2 ? .8 : 1.);
                float steps = .5+.5*sin(pit*974.)*(1.-smoothstep(.002,.007,pixel));
                float crest = 1.-abs(2.*Texture2DSampleLevel(NoiseMap,NoiseMapSampler,bed*4.+field*.38,mip+.7).r-1.);
                rock *= .48+.7*shelf+.42*crest;
                if (region == 1)
                {
                    // Wind-stripped bands curve around the same pole as
                    // the dust ring. Keep the mineral scan in the ridges.
                    float latitude = dot(n,normalize(float3(-.234,.238,.943)))+.038*field+.018*shelf;
                    float band = .5+.27*sin(23.*latitude)+.14*sin(49.*latitude+.6)+.08*sin(92.*latitude);
                    rock *= lerp(float3(.45,.30,.24),float3(1.05,.94,.84),band);
                }
                rock = lerp(rock,land*(.13+.47*steps)*(.35+6.*pit),cut);
                // Work lights trace the rim through the terminator.
                float lamps = .5+.5*cos(32.*atan2(site.y-.08,site.x+.12));
                float night = 1.-smoothstep(0.,.28,dot(n,sun));
                emission = float3(.95,.49,.11)*cut*lamps*night*smoothstep(.096,.11,pit);
                float frost = region==3 ? smoothstep(.5,.84,abs(n.z)+.24*(shelf-.5)) : 0.;
                rock = lerp(rock,float3(.64,.74,.82)*(.4+crest*.48),frost);
            }
            float lambert = saturate(dot(n,sun)+.21*(relief-.16));
            if (region == 1 || region == 2 || giant || forge)
            {
                // Targets and white beams often cross the day side.
                // Compress highlights without lifting the night side.
                float terminator = dot(n,sun)+.09*(relief-.16);
                lambert = smoothstep(-.05,.15,terminator)*saturate(terminator);
                rock *= (giant ? .37 : .29)/(1.+.82*max(rock.r,max(rock.g,rock.b)));
                if (region == 2) rock *= .17+2.6*relief; // Deep rust veins.
                if (!forge) emission *= .45;
            }
            else if (frontier) rock *= .62; // Hold HUD text over the ice.
            float3 bounce = float3(.002,.004,.009)+scatter*.012;
            sky = emission + bounce + rock*(.022+1.04*lambert) + air*pow(1.-grazing,3.);
        }
        else
        {
            float3 paint = Texture2DSampleLevel(Surface,SurfaceSampler,uv,mip).rgb;
            float diffuse = dot(n,sun);
            float ocean = smoothstep(.01,.12,paint.b-paint.r);
            float spec = ocean * pow(saturate(dot(reflect(ray,n),sun)),74.);
            // A broad weather front with finer broken clouds. Shift the shadow
            // toward the sun so the clouds sit above the coastline.
            float2 uvCloud = uv*float2(12.,7.);
            float warp = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,uvCloud*.5,mip).r;
            float bend = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,uvCloud.yx*.25+.38,mip).r;
            uvCloud += .24 * float2(warp-.5,bend-.5) + float2(.074*sin(uv.y*53.),0.);
            float cl = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,uvCloud,mip).r;
            float2 weather = uvCloud*3.+.16*cl;
            float shadow = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,uvCloud+float2(.009,-.007),mip).r;
            float fine = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,weather,mip+.36).r;
            float curl = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,weather*3.+fine*.12,mip+1.2).r;
            float cirrus = Texture2DSampleLevel(NoiseMap,NoiseMapSampler,weather*8.+curl*.14,mip+2.).r;
            float cover = smoothstep(.42,.677,.43*cl+.21*warp+.19*fine+.11*curl+.06*cirrus);
            float3 cloudLight = float3(.69,.78,.85)*(.52+.33*fine+.24*curl+.17*cirrus)
                               +float3(.95,.74,.56)*saturate(cl-shadow)*.9;
            float3 water = lerp(paint*float3(.53,.69,.78),float3(.008,.054,.107),ocean*.54);
            float3 base = lerp(water * (1.-.7*smoothstep(.42,.69,shadow)),cloudLight,cover);
            float3 day = base * (1.38*saturate(diffuse)+.008) + spec*float3(1.,.85,.57)*(1.-cover);
            float night = smoothstep(.04,.18,paint.r) * (1.-ocean) * (1.-cover) * (1.-smoothstep(-.22,.05,diffuse));
            float2 block = floor(uv*float2(4200,2100));
            float city = frac(52.982*frac(dot(block,float2(.06711,.005837))));
            float power = night * smoothstep(.51,.76,warp)*smoothstep(.34,.62,fine)
                        * (.034+pow(city,9.)) * saturate(1.-mip*.39);
            float3 dawn = float3(.11,.037,.012)*exp(-18.*abs(diffuse-.044))
                        *pow(1.-grazing,1.7)*(.32+.68*cover);
            sky = day + power*float3(.97,.47,.16) + dawn + air*pow(1.-grazing,3.2) +
                  float3(.012,.062,.16)*saturate(diffuse+.12) + float3(.001,.004,.011);
        }
    }
    sky += air * (1.28*exp(-abs(altitude)/7.) + .21*exp(-abs(altitude)/41.));
}
// Outer Patrol's tilted dust ring. Ray depth hides the far side behind
// the planet and a cylindrical umbra darkens the arc opposite the sun.
[branch] if (region==1 && along>0.)
{
    float3 pole = normalize(float3(-.234,.238,.943));
    float denom = dot(ray,pole);
    if (abs(denom)>.0001)
    {
        float distanceToRing = dot(center,pole)/denom;
        float3 disk = (distanceToRing*ray-center)/(1.6*radius);
        float r = length(disk);
        float surfaceDepth = along-sqrt(max(0.,radius*radius-dot(radial,radial)));
        if (distanceToRing>0. && (altitude>0. || distanceToRing<surfaceDepth) && r>.68 && r<.99)
        {
            float width = footprint*distanceToRing/(1.6*radius*abs(denom));
            float bands = .46+(.18*sin(131.*r)+.10*sin(207.*r+1.1))*(1.-smoothstep(.006,.026,width));
            bands *= .10+.90*smoothstep(.005,.024,abs(r-.81));
            float edges = smoothstep(.68,.74,r)*(1.-smoothstep(.94,.99,r));
            float side = dot(disk,sun);
            float lit = side>0. ? 1. : smoothstep(.60,.65,length(disk-sun*side));
            float3 dustLight = float3(.23,.135,.048)*(.48+.82*bands)*(.09+.91*lit);
            sky = lerp(sky,dustLight,edges*bands*.77);
        }
    }
}
return sky;
