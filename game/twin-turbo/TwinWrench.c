// Four short ratchet strokes. The ring stays attached to the rear service
// bracket, independent of the rider's arm length and swivel direction.
static void Twin_RepairTool(TwinRig *rig,TwinMount mount,int time,int side,u32 key)
{
    const float beat=(time%(TWIN_SECOND/2))*(12.56637f/TWIN_SECOND);
    const float tilt=.57f-.43f*cosf(beat);
    const float c=cosf(tilt),s=sinf(tilt);
    const float yaw=.31f+.17f*sinf(beat),cy=cosf(yaw),sy=sinf(yaw);
    const float x=side*.629f,y=mount.lift+.48f,z=mount.z-.127f;
    Twin_Rod(rig,(PreviewPoint){side*.31f,y-.083f,z+.11f},(PreviewPoint){x,y,z},.091f,0x4d4976);
    const int first=rig->points;
    Twin_Mesh(rig,&s_twinWrench,key,0,0,0);
    for (int j=first;j<rig->points;j++)
    {
        const PreviewPoint p=rig->vertex[j];
        const float x1=p.x*c+p.y*s;
        rig->vertex[j]=(PreviewPoint){x+side*(x1*cy+p.z*sy),y+p.y*c-p.x*s,z+p.z*cy-x1*sy};
    }
}
