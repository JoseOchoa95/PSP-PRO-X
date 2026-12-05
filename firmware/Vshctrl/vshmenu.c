/*
 * This file is part of PRO CFW.

 * PRO CFW is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * PRO CFW is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with PRO CFW. If not, see <http://www.gnu.org/licenses/ .
 */

#include <pspsdk.h>
#include <pspsysmem_kernel.h>
#include <pspkernel.h>
#include <psputilsforkernel.h>
#include <pspsysevent.h>
#include <pspiofilemgr.h>
#include <pspctrl.h>
#include <stdio.h>
#include <string.h>
#include "utils.h"
#include "libs.h"
#include "systemctrl.h"
#include "printk.h"
#include "systemctrl_se.h"
#include "systemctrl_private.h"
#include "../Satelite/ui.h"
#include "main.h"

static int (*g_VshMenuCtrl) (SceCtrlData *, int);
static SceUID g_satelite_mod_id = -1;

int (*g_sceCtrlReadBufferPositive) (SceCtrlData *, int) = NULL;

int vctrlVSHRegisterVshMenu(int (* ctrl)(SceCtrlData *, int))
{
	u32 k1;
   
	k1 = pspSdkSetK1(0);
	g_VshMenuCtrl = (void *) ((u32) ctrl | 0x80000000);
	pspSdkSetK1(k1);

	return 0;
}

int vctrlVSHUpdateConfig(SEConfig *config)
{
	u32 k1;
	int ret;

   	k1 = pspSdkSetK1(0);
	memcpy(&conf, config, sizeof(conf));
	ret = sctrlSESetConfig(&conf);
	pspSdkSetK1(k1);

	return ret;
}

int vctrlVSHExitVSHMenu(SEConfig *config, char *videoiso, int disctype)
{
	u32 k1;
	int ret;

   	k1 = pspSdkSetK1(0);
	ret = vctrlVSHUpdateConfig(config);

	if (conf.vshcpuspeed != 0) {
		SetSpeed(conf.vshcpuspeed, conf.vshbusspeed);
	} else {
		SetSpeed(222, 111);
	}

	g_VshMenuCtrl = NULL;
	pspSdkSetK1(k1);
	
	return ret;
}

static SceUID load_satelite(void)
{
	SceUID modid;
	const char *mod = PATH_SATELITE;
	SceKernelLMOption opt = {
		.size = 0x14,
		.flags = 0,
		.access = 1,
		.position = 1,
	};

	modid = sceKernelLoadModule(mod, 0, &opt);
	printk("%s: loading %s -> 0x%08X\n", __func__, mod, modid);

	return modid;
}

#if defined(PROX_NATIVE_INSTALL_PREVIEW) || defined(PROX_NATIVE_BACKGROUND)
#include "native_query_provider.h"
#include "native_completion_preview.h"
#endif
#ifdef PROX_NATIVE_DEDICATED_OTA
#include "native_error_text.h"
#endif
int _sceCtrlReadBufferPositive(SceCtrlData *ctrl, int count)
{
	int ret;
	u32 k1;
	SceUID modid;

	ret = (*g_sceCtrlReadBufferPositive)(ctrl, count);
	k1 = pspSdkSetK1(0);
#ifdef PROX_NATIVE_DEDICATED_OTA
	if (ret > 0 && ret <= count && prox_native_update_power_dialog_open()) {
		for (int i = 0; i < ret; ++i)
			ctrl[i].Buttons &= ~PSP_CTRL_CIRCLE;
	}
#endif

#if defined(PROX_NATIVE_INSTALL_PREVIEW) || defined(PROX_NATIVE_BACKGROUND)
	/* Diagnostic-only bounded input ownership, never a permanent global lock. */
	if (ret > 0 && ret <= count && prox_native_install_preview_locked()) {
		int i;
		for (i=0;i<ret;++i) {
			prox_native_completion_buttons(ctrl[i].Buttons);
			ctrl[i].Buttons=0; ctrl[i].Lx=128; ctrl[i].Ly=128;
		}
		goto exit;
	}
#endif

	if (sceKernelFindModuleByName("VshCtrlSatelite")) {
		if (g_VshMenuCtrl) {
			(*g_VshMenuCtrl)(ctrl, count);
		} else {
			if (g_satelite_mod_id >= 0) {
				if (sceKernelStopModule(g_satelite_mod_id, 0, 0, 0, 0) >= 0) {
					sceKernelUnloadModule(g_satelite_mod_id);
				}
			}
		}
	} else {
		/* filter out fault PSP sending dead keyscan */
		if ((ctrl->Buttons & ALL_CTRL) != PSP_CTRL_SELECT) {
			goto exit;
		}
		
		// Block Satellite Menu in OSK
		if (sceKernelFindModuleByName("sceVshOSK_Module"))
			goto exit;

		// Block Satellite while using Skype
		if (sceKernelFindModuleByName("Skyhost"))
			goto exit;

		// Block Satellite Menu in HTML Viewer (Bugged on Thread Monitor too, this is faster...)
		if (sceKernelFindModuleByName("htmlviewer_plugin_module"))
			goto exit;

		// Block Satellite while mounting USB
		if (sceKernelFindModuleByName("sceUSB_Stor_Driver"))
			goto exit;

		// Block Recovery menu
		if (sceKernelFindModuleByName("Recovery"))
			goto exit;
		
		// Block Satellite Menu in NP Signup Module (Blue PSN Login Screen)
		if (get_thread_id("SceNpSignupEvent") >= 0)
			goto exit;

		// Block Satellite Menu while playing Music
		if (get_thread_id("VshCacheIoPrefetchThread") >= 0)
			goto exit;

		// Block Satellite Menu while watching Videos
		if (get_thread_id("VideoDecoder") >= 0 || get_thread_id("AudioDecoder") >= 0)
			goto exit;

		// Block Satellite Menu while a Standard Dialog / Error is displayed
		if (get_thread_id("ScePafJob") >= 0)
			goto exit;

		// Block Satellite Menu in PSN Store
		if (get_thread_id("ScePSStoreBrowser2") >= 0)
			goto exit;

		// Block Satellite while accessing a DHCP Router
		if (get_thread_id("SceNetDhcpClient") >= 0)
			goto exit;

		// Block Satellite Menu in Go!cam [Yoti]
		if (sceKernelFindModuleByName("camera_plugin_module"))
			goto exit;

		printk("%s: loading satelite\n", __func__);
		modid = load_satelite();

		if (modid >= 0) {
			g_satelite_mod_id = modid;
			modid = sceKernelStartModule(g_satelite_mod_id, 0, 0, 0, 0);

			if (modid < 0) {
				printk("%s: start module -> 0x%08X\n", __func__, modid);
			}

			ctrl->Buttons &= (~PSP_CTRL_SELECT); // Filter SELECT
		}
	}
	
exit:
	pspSdkSetK1(k1);
	
	return ret;
}
