// Room coordinates, in metres relative to the preview's isolated deck.
float3 p = (PositionCM - float3(0,0,500000))*.01;
float2 uv = p.xy + p.z*float2(.37,.91);
float4 film = Texture2DSample(Weather,WeatherSampler,uv*.37);
float4 grain = Texture2DSample(Weather,WeatherSampler,uv*2.35);
float wear = saturate(.62*grain.g+.38*film.r);
float3 base = Paint;
float rough = Finish.x;
if (Finish.z < -.5)
{
    // One thin broken stripe. Preserve its coverage on the far side of the disk.
    float radius = length(p.xy);
    float turn = atan2(p.y,p.x)*.15915494-.3888889;
    float arc = abs(frac(turn*12.+.5)-.5)*radius*.523599;
    float aa = max(.004,fwidth(radius)*.55);
    float edge = min(arc,min(abs(radius-3.55),abs(radius-4.04)));
    float seam = 1.-smoothstep(.002,.013+aa,edge);
    float stripe = (1.-smoothstep(.013-aa,.018+aa,abs(radius-3.34))) *
        smoothstep(.028,.052,arc) * smoothstep(.15,.36,wear);
    float2 foot = float2(p.x,abs(p.y));
    float contact = min(length(max(abs(foot-Feet.xy)-float2(.35,.225),0.)),
                        length(max(abs(foot-Feet.zw)-float2(.35,.225),0.)));
    float dirt = max(exp2(-contact*2.8),smoothstep(2.6,3.8,radius));
    float oil = smoothstep(.41,.66,film.r*.62+film.g*.38)*(.46+dirt*.54);
    float scuff = smoothstep(.53,.82,wear)*dirt;
    base *= (.78+film.g*.32+grain.r*.15-.63*oil+.50*scuff);
    base = lerp(base,float3(.51,.21,.035),stripe);
    base *= (1.-.75*seam)*(.36+.64*smoothstep(0.,.16,contact))*(.48+.52*smoothstep(.6,2.7,radius));
    rough = clamp(rough-.17*oil+.13*grain.g-.09*scuff,.24,.68);

}
else if (Finish.z == 0.)
{
    // Distance from the second nearest box face gives worn arrises without UV seams.
    float3 q = abs(LocalCM)*.02;
    float rim = smoothstep(.84,1.,max(min(q.x,q.y),min(q.z,max(q.x,q.y))));
    float chips = smoothstep(.54,.79,wear+.20*rim);
    base = lerp(base,float3(.16,.15,.14),chips*step(.22,Paint.r)*.83);
    base *= .66+wear*.59+rim*.53;
    base += float3(.044,.045,.047)*rim*rim*smoothstep(.22,.64,wear);
    rough = saturate(rough+.24*(wear-.46));
}
return float4(base,rough);
