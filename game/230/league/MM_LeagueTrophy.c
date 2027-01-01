// Faceted gold cup, built once for the native map renderer. A material
// highlight moves across the facets as the Cup turns in the spotlights.
enum { TROPHY_SIDES=20, TROPHY_TUBE=6, TROPHY_CAP=1400 };
enum TrophyFinish { TROPHY_GOLD, TROPHY_BRIGHT, TROPHY_SHADE, TROPHY_BASE, TROPHY_INLAY };
typedef struct { float x,y,z; } TrophyPoint;
static struct
{
	NativeFlatFace faces[TROPHY_CAP];
	struct { float x,z; int finish; } light[TROPHY_CAP];
	int count;
} s_trophy;

static void Trophy_Facet(TrophyPoint a,TrophyPoint b,TrophyPoint c,TrophyPoint d,
                         float nx,float nz,int finish)
{
	const TrophyPoint vertices[]={a,b,c,a,c,d};
	if (s_trophy.count+2>TROPHY_CAP) { return; }
	for (int t=0;t<2;t++)
	{
		int k=s_trophy.count++;
		s_trophy.light[k].x=nx;
		s_trophy.light[k].z=nz;
		s_trophy.light[k].finish=finish;
		for (int j=0;j<3;j++)
		{
			TrophyPoint p=vertices[t*3+j];
			s16 *v=&s_trophy.faces[k].xyz[3*j];
			v[0]=(s16)roundf(NATIVE_FLAT_SCALE*p.x);
			v[1]=(s16)roundf(NATIVE_FLAT_SCALE*p.y);
			v[2]=(s16)roundf(NATIVE_FLAT_SCALE*p.z);
		}
	}
}

static TrophyPoint Trophy_Grip(int side,int joint,float angle)
{
	static const int path[][2]={{20,30},{30,34},{36,32},{38,27},{36,20},{30,13},{19,8},{12,5}};
	int last=(int)len(path)-1;
	int a=joint ? joint-1:0,b=joint<last ? joint+1:last;
	float dx=(float)(path[b][0]-path[a][0]),dy=(float)(path[b][1]-path[a][1]);
	float r=2.4f*cosf(angle)/sqrtf(dx*dx+dy*dy);
	return (TrophyPoint){side*(path[joint][0]-dy*r),path[joint][1]+dx*r,sinf(angle)*2.4f};
}

static void Trophy_Build(void)
{
	if (s_trophy.count) { return; }
	// Height, radius and finish of the band below this ring.
	static const int rings[][3]={
		{-40,0,0},{-40,18,TROPHY_SHADE},{-38,20,TROPHY_GOLD},{-36,20,TROPHY_BRIGHT},
		{-35,18,TROPHY_SHADE},{-28,16,TROPHY_BASE},{-27,17,TROPHY_BRIGHT},{-25,17,TROPHY_GOLD},
		{-24,13,TROPHY_BRIGHT},{-22,12,TROPHY_GOLD},{-19,6,TROPHY_SHADE},{-16,4,TROPHY_GOLD},
		{-12,4,TROPHY_BRIGHT},{-10,7,TROPHY_GOLD},{-7,6,TROPHY_BRIGHT},{-5,5,TROPHY_SHADE},
		{-2,12,TROPHY_SHADE},{3,18,TROPHY_GOLD},{10,22,TROPHY_GOLD},{18,24,TROPHY_GOLD},
		{26,25,TROPHY_GOLD},{27,26,TROPHY_BRIGHT},{30,26,TROPHY_INLAY},{33,26,TROPHY_INLAY},
		{34,26,TROPHY_BRIGHT},{36,27,TROPHY_GOLD},{38,27,TROPHY_BRIGHT},{39,25,TROPHY_BRIGHT},
		{38,23,TROPHY_GOLD},{28,22,TROPHY_SHADE},{24,0,TROPHY_SHADE}
	};
	const float turn=6.2831853f;
	for (int i=0;i<TROPHY_SIDES;i++)
	{
		float a=i*turn/TROPHY_SIDES, b=(i+1)*turn/TROPHY_SIDES;
		float ax=cosf(a), az=sinf(a), bx=cosf(b), bz=sinf(b);
		for (int j=1;j<(int)len(rings);j++)
		{
			int material=rings[j][2];
			if (material==TROPHY_INLAY && ((i+j)&1)) { material=TROPHY_BASE; }
			float y=(float)rings[j-1][0], h=(float)rings[j][0];
			float r=(float)rings[j-1][1], s=(float)rings[j][1];
			Trophy_Facet((TrophyPoint){r*ax,y,r*az},(TrophyPoint){r*bx,y,r*bz},
			             (TrophyPoint){s*bx,h,s*bz},(TrophyPoint){s*ax,h,s*az},
			             (ax+bx)*.5f,(az+bz)*.5f,material);
		}
	}
	for (int side=-1;side<=1;side+=2)
	{
		for (int i=0;i<TROPHY_TUBE;i++)
		{
			float a=i*turn/TROPHY_TUBE,b=(i+1)*turn/TROPHY_TUBE;
			for (int j=0;j<7;j++)
			{
				Trophy_Facet(Trophy_Grip(side,j,a),Trophy_Grip(side,j+1,a),Trophy_Grip(side,j+1,b),
				             Trophy_Grip(side,j,b),side*cosf(a),sinf(a),i==1?TROPHY_BRIGHT:TROPHY_GOLD);
			}
		}
	}
}

static void Trophy_Draw(int x,int y,float size,float angle)
{
	if (size<=0) { return; }
	const float cs=cosf(angle),sn=sinf(angle);
	for (int i=0;i<s_trophy.count;i+=2)
	{
		const float nx=cs*s_trophy.light[i].x-sn*s_trophy.light[i].z;
		float glint=fmaxf(0,1-fabsf(nx+.41f)*3.3f)+fmaxf(0,1-fabsf(nx-.79f)*5.5f);
		float light=.53f-.29f*nx+.64f*glint;
		switch (s_trophy.light[i].finish)
		{
			case TROPHY_BRIGHT: light+=.34f; break;
			case TROPHY_SHADE: light*=.54f; break;
			case TROPHY_BASE: light*=.15f; break;
			case TROPHY_INLAY: light=.85f+.22f*glint; break;
			default: break;
		}
		u8 *rgb=s_trophy.faces[i].rgb;
		rgb[0]=(u8)fminf(255,45+332*light);
		rgb[1]=(u8)fminf(255,14+205*light);
		rgb[2]=(u8)fminf(255,7+34*light+460*fmaxf(0,light-.98f));
		if (s_trophy.light[i].finish==TROPHY_BASE)
		{
			rgb[0]=(u8)(12+95*light); rgb[1]=(u8)(15+104*light); rgb[2]=(u8)(31+149*light);
		}
		memcpy(s_trophy.faces[i+1].rgb,rgb,3);
	}
	float width=size*1.77778f*Widescreen_GetFactor()/1000.0f;
	const NativeFlatView view={.x=(float)x,.y=(float)y,.right={cs*width,0,-sn*width},
		.down={sn*size*.16f,-size*.987f,cs*size*.16f},.toward={sn*.010f,.0016f,cs*.010f}};
	struct DB *db=GAME_TRACKER->backBuffer;
	NativeScenery_DrawFlat(s_trophy.faces,s_trophy.count,&view,&db->primMem,db->otMem.uiOT);
}
