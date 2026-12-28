// Synthetic fixture only. Compile with DXC -T vs_6_0 and -T vs_6_6,
// -D PLAIN / COND / INDIRECT / CM / CLAMP into base-<profile>-<lowercase flag>.dxil.
cbuffer cbObjMatrix:register(b5){float4x3 VC_aObjMatrix[2];};
struct Instance {float4x3 mWorld; float4 clip; uint matricesData; uint cmMatricesOffset; uint ccMatricesOffset; uint prevMatricesOffset; float4 pad[8];};
cbuffer cbInstanceData:register(b4){Instance VC_InstanceData[2];};
cbuffer cbInstanceIdxParam:register(b10){int VC_InstanceIdxOffset;};
ByteAddressBuffer g_InstanceIndexBuffer : register(t25);
float4 main(float4 p:POSITION,uint4 idx:BLENDINDICES,float4 w:BLENDWEIGHT,uint inst:SV_InstanceID):SV_Position {
uint s=inst+VC_InstanceIdxOffset;
#if defined(INDIRECT) || defined(CAST)
s=g_InstanceIndexBuffer.Load(s*4);
#endif
#ifdef COND
s=VC_InstanceIdxOffset<0?g_InstanceIndexBuffer.Load(inst*4):s;
#endif
#ifdef CM
uint base=(VC_InstanceData[s].cmMatricesOffset>>8)&255u;
#else
uint base=(VC_InstanceData[s].matricesData>>8)&255u;
#endif
#if defined(CAST)
uint4 a=uint4(float4(idx))+base;
#elif defined(CLAMP)
uint4 a=min(idx,3u)+base;
#else
uint4 a=min(idx,63u)+base;
#endif
return float4(mul(p, VC_aObjMatrix[a.x])*w.x + mul(p,VC_aObjMatrix[a.y])*w.y + mul(p, VC_aObjMatrix[a.z])*w.z + mul(p,VC_aObjMatrix[a.w])*w.w,1);
}
