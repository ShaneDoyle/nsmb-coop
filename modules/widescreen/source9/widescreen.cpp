// Original by gamemasterplc
// Updated by TheGameratorT

#include <nsmb_nitro.hpp>
#include <nsmb/game/stage/camera.hpp>
#include <nsmb/game/stage/layout/stagelayout.hpp>
#include <nsmb/game/stage/layout/data/entrance.hpp>
#include <nsmb/core/entity/scene.hpp>
#include <nsmb/core/net.hpp>
#include <nsmb/core/wifi.hpp>
#include <nsmb/core/graphics/2d/oam.hpp>

namespace Widescreen
{
	u8 enabled[2];
	u8 shouldApply[2];

	MtxFx22 affineBgMtx[2] = {
		{ 0x1000, 0, 0, 0x1000 },
		{ 0x1300, 0, 0, 0x1000 } // x_scale = ((0x1000 * 3ds_scr_size) / ds_scr_size)
	};

	s8 affineBgOffX[2] = {
		0,
		-20 // x_offset = ((3ds_scr_size - ds_scr_size) / 2) * (3ds_scr_size / ds_scr_size)
	};

	bool canApply(u32 playerID)
	{
		if (!enabled[playerID])
			return false;

		if (Scene::currentSceneID == scast<u16>(SceneID::Stage))
		{
			if (scast<u32>(Entrance::spawnEntrance[playerID]->flags & EntranceFlags::SubScreen) != 0)
				return false;

			// Do not apply widescreen if the camera is bound to a width no larger than the DS screen

			fx32 cameraBoundWidth;
			if (Game::wrapType != WrapType::None)
			{
				// The game does not set the camera limits in wrap around levels
				cameraBoundWidth = Game::wrapX + 1;
			}
			else
			{
				fx32 cameraLimitStart = rcast<fx32*>(0x020CAD6C)[playerID];
				fx32 cameraLimitEnd = rcast<fx32*>(0x020CADEC)[playerID];
				cameraBoundWidth = cameraLimitEnd - cameraLimitStart;
			}

			if (cameraBoundWidth <= (256 << FX32_SHIFT))
				return false;
		}

		return true;
	}

	void loadSaveOption()
	{
		Widescreen::enabled[0] = (Save::optionSave.flags & (1 << 1)) != 0;
	}
}

extern "C"
{
	void CoopSym_fun0200738C();
	void CoopSym_StageCamera_calcPosition(Vec3* out, StageCamera* camera, fx32 x, fx32 y, fx32 z);
}

ncp_call(0x02006F74)
void call_02006F74()
{
	for (u32 consoleID = 0; consoleID < Wifi::getCommunicatingConsoleCount(); consoleID++)
	{
		Widescreen::shouldApply[consoleID] = Widescreen::canApply(consoleID);
	}
	CoopSym_fun0200738C();
}

void StageFX_customOamDraw(GXOamAttr* oamAttrs, s32 x, s32 y, OAM::Flags flags, u8 palette, u8 affineSet, const Vec2* scale, s16 rot, const s16 rotCenter[2], OAM::Settings settings)
{
	if (!Widescreen::shouldApply[Game::localPlayerID])
	{
		OAM::draw(oamAttrs, x, y, flags, palette, affineSet, scale, rot, rotCenter, settings);
		return;
	}

	// Apply horizontal scaling for widescreen:
	// 0xD80 is approximately (256 / 304 * 0x1000), chosen to minimize gaps between objects when rendering in widescreen mode.
	Vec2 newScale = *scale;
	newScale.x = FX_Mul(newScale.x, 0xD80);

	// Animation fix:
	// If scale->x is not the default (0x1000), adjust the X position of the first OAM entry to prevent gaps during animation.
	u32 fixX = scale->x != 0x1000;

	oamAttrs[0].x += fixX;
	OAM::draw(oamAttrs, x, y, flags, palette, affineSet, &newScale, rot, rotCenter, settings);
	oamAttrs[0].x -= fixX;
}

ncp_set_call(0x020FC200, 10, StageFX_customOamDraw)
ncp_set_call(0x020FBCE8, 10, StageFX_customOamDraw)

// The camera position also sets the range models wrap into, half the level width to each side of the screen's left edge.
// Shift that range by the extra widescreen width so that models on the right of the screen do not wrap to the left.
void StageCamera_customCalcPosition(Vec3* out, StageCamera* camera, fx32 x, fx32 y, fx32 z)
{
	fx32 wrapOffset = 0;
	if (Game::wrapType == WrapType::Scrolling && Widescreen::shouldApply[Game::localPlayerID])
		wrapOffset = (304 - 256) << FX32_SHIFT;

	CoopSym_StageCamera_calcPosition(out, camera, x + wrapOffset, y, z);
	out->x -= wrapOffset;
}

ncp_set_call(0x020CE36C, 10, StageCamera_customCalcPosition)

ncp_asmfunc void Widescreen_ASM()
{asm(R"(
Widescreen_shouldApplyForLocalPlayer:
	PUSH    {R0-R1,LR}
	LDR     R1, =_ZN3Net8localAidE
	LDRB    R1, [R1]
	LDR     R0, =_ZN10Widescreen11shouldApplyE
	LDRB    R0, [R0,R1]
	CMP     R0, #0
	POP     {R0-R1,PC}

@ ================ STAGE ================

@ 3D Camera
ncp_jump(0x020ADB38, 0)
	LDR     R2, =_ZN10Widescreen11shouldApplyE
	LDRB    R2, [R2,R1]
	CMP     R2, #0                                          @ Check if Widescreen
	BEQ     skip_scale_stage_camera                         @ Skip If Not Wide
	MOV     R4, R4, ASR#8                                   @ Downshift Camera Right Edge
	LDR     R2, =304                                        @ Scale Value for Camera Right Edge
	MUL     R4, R2                                          @ Scale Camera Right Edge
skip_scale_stage_camera:
	STR     R4, [R12,R1,LSL#2]                              @ Set Camera Right Edge (Keep replaced instruction)
	B       0x20ADB3C                                       @ Return to Game

@ Tileset
ncp_jump(0x02007508)
	BL      0x206232C                                       @ Generate Affine Parameters for Background (Keep replaced instruction)
	BL      Widescreen_shouldApplyForLocalPlayer
	BEQ     0x200750C                                       @ Return to Game If Not Wide
	LDR     R0, =0x2085BD4                                  @ Background Struct Address
	LDR     R0, [R0, #8]                                    @ Get Background Main Affine Parameter Pointer
	LDR     R3, =0x4000020                                  @ Hardware Affine Parameters Register
	LDR     R1, =304                                        @ Scale Value for Affine Backgrounds
	LDR     R2, [R0]                                        @ Get Main Affine A Parameter
	MUL     R2, R1                                          @ Scale Main Affine A Parameter
	MOV     R2, R2, ASR#12                                  @ Convert Main Affine A Parameter to Fixed Point
	STRH    R2, [R3]                                        @ Set Main Affine A Parameter
	LDR     R2, [R0, #8]                                    @ Get Main Affine C Parameter
	MUL     R2, R1                                          @ Scale Main Affine C Parameter
	MOV     R2, R2, ASR#12                                  @ Convert Main Affine C Parameter to Fixed Point
	STRH    R2, [R3, #4]                                    @ Set Main Affine C Parameter
	B       0x200750C                                       @ Return to Game

@ Foreground
ncp_jump(0x020075D0)
	BL      0x206232C                                       @ Generate Affine Parameters for Backgrounds (Keep replaced instruction)
	BL      Widescreen_shouldApplyForLocalPlayer
	BEQ     0x20075D4                                       @ Return to Game If Not Wide
	LDR     R0, =0x2085BD4                                  @ Background Struct Address
	LDR     R0, [R0, #12]                                   @ Get Background Main Affine Parameter Pointer
	LDR     R3, =0x4000030                                  @ Hardware Affine Parameters Register
	LDR     R1, =304                                        @ Scale Value for Affine Backgrounds
	LDR     R2, [R0]                                        @ Get Main Affine A Parameter
	MUL     R2, R1                                          @ Scale Main Affine A Parameter
	MOV     R2, R2, ASR#12                                  @ Convert Main Affine A Parameter to Fixed Point
	STRH    R2, [R3]                                        @ Set Main Affine A Parameter
	LDR     R2, [R0, #8]                                    @ Get Main Affine C Parameter
	MUL     R2, R1                                          @ Scale Main Affine C Parameter
	MOV     R2, R2, ASR#12                                  @ Convert Main Affine C Parameter to Fixed Point
	STRH    R2, [R3, #4]                                    @ Set Main Affine C Parameter
	B       0x20075D4                                       @ Return to Game

@ Sprites
ncp_jump(0x0200DC60)
	LDR     R1, [R1,R2,LSL#2]                               @ Sprite X Position Scale (Keep replaced instruction)
	BL      Widescreen_shouldApplyForLocalPlayer
	BEQ     0x200DC64                                       @ Return to Game If Not Wide
	LDR     R2, =304                                        @ Scale Value for Sprite X Position
	MUL     R1, R2                                          @ Scale Sprite X Position
	MOV     R1, R1, ASR#8                                   @ Downshift Sprite X Position Scale
	B       0x200DC64                                       @ Return to Game

ncp_jump(0x020ADBEC, 0)
	PUSH    {R2,R12}
	LDR     R2, =_ZN10Widescreen11shouldApplyE
	LDRB    R2, [R2,R1]
	CMP     R2, #0                                          @ Check if Widescreen
	BEQ     skip_scale_stage_oam                            @ Skip If Not Wide
	LDR     R2, =304                                        @ Sprites X Scale Value
	MUL     R12, R2                                         @ Scale Sprites X Scale
	MOV     R12, R12, ASR#8                                 @ Downshift Sprites X Scale
skip_scale_stage_oam:
	STR     R12, [R3,R1,LSL#4]                              @ Update Sprites X Scale
	POP     {R2,R12}
	B       0x20ADBF0                                       @ Return to Game

@ 1-1 Background Fix
ncp_jump(0x020B9220, 0)
	BL      Widescreen_shouldApplyForLocalPlayer
	BEQ     skip_bg_1_1_fix
	CMP     R4, #0xE8000
	B       0x020B9224
skip_bg_1_1_fix:
	CMP     R4, #0x100000
	B       0x020B9224

@ ================ WORLDMAP ================

@ 3D Camera
ncp_jump(0x020D1B80, 8)
	BL      Widescreen_shouldApplyForLocalPlayer
	LDREQ   R2, =((256*64)/3)                               @ Aspect Ratio of Normal World Map
	LDRNE   R2, =((304*64)/3)                               @ Aspect Ratio of Wide World Map
	B       0x20D1B84                                       @ Return to Game

@ Pause Textbox
ncp_jump(0x020D8AC4, 8)
	BL      Widescreen_shouldApplyForLocalPlayer
	LDREQ   R1, =((256*25)/16)                              @ X Scale of Pause Screen Textbox in Normal World Map
	LDRNE   R1, =((304*25)/16)                              @ X Scale of Pause Screen Textbox in Wide World Map
	STR     R1, [R2,#0x54]                                  @ Set X Scale of Pause Screen Textbox in World Map
	B       0x20D8AC8                                       @ Return to Game

ncp_over(0x020D8AC8, 8)
	MOV     R1, #0x190
ncp_endover()
)");}
