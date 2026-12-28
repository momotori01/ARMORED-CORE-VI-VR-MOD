cbuffer cbObjMatrix : register(b5) { float4x3 VC_aObjMatrix[2]; };
cbuffer cbInstanceIdxParam : register(b10) { int VC_InstanceIdxOffset; };
ByteAddressBuffer g_InstanceIndexBuffer : register(t25);
float4 main(float4 p:POSITION,uint4 idx:BLENDINDICES,float4 w:BLENDWEIGHT,uint inst:SV_InstanceID):SV_Position {
#if DIRECT
uint a=idx.x;
#else
uint a=idx.x+VC_InstanceIdxOffset+g_InstanceIndexBuffer.Load(inst*4);
#endif
uint b=idx.y;
return float4(mul(p, VC_aObjMatrix[a])*w.x + mul(p,VC_aObjMatrix[b])*w.y,1);
}
