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

#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspctrl.h>
#include <pspsdk.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>
#include "kubridge.h"
#include "utils.h"

#include "galaxy.h"
#include "inferno.h"

#if defined(CONFIG_660) || defined(CONFIG_661)
#include "march33_660.h"
#endif

#ifdef CONFIG_639
#include "march33.h"
#endif

#ifdef CONFIG_635
#include "march33.h"
#endif

#ifdef CONFIG_620
#include "march33_620.h"
#endif

#include "popcorn.h"
#include "satelite.h"
#include "stargate.h"
#include "systemctrl.h"
#include "usbdevice.h"
#include "vshctrl.h"
#include "recovery.h"
#include "config.h"
#include "../Updater/ota_installer.h"
#ifdef PROX_NATIVE_RESIDENT_QUERY
#include <stdint.h>
#include "prox_resident_image.h"
#include "prox_resident_retirement.h"
#include "resident_preinstall.h"
#ifndef PROX_RESIDENT_BUILTIN_COMPLETION
#include "resident_completion.h"
#endif
int prox_provision_resident_image(void);
#endif

#include "../Permanent/ppatch_config.h"

// VSH module can write F0/F1
PSP_MODULE_INFO("PROUpdater", 0x0800, 1, 0);

/* Define the main thread's attribute value (optional) */
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(64);
PSP_HEAP_SIZE_KB(1024);

#include "prox_product.h"
#define VERSION_STR "PRO-X v" PROX_PRODUCT_VERSION
#define printf pspDebugScreenPrintf

int psp_model = 0;
u32 psp_fw_version;
int disable_smart = 0;
static u8 g_buf[64*1024] __attribute__((aligned(64)));
static u8 g_buf2[64*1024] __attribute__((aligned(64)));

void cleanup_exit(void)
{
	if (prox_ota_cleanup_modules()) return;
	sceIoRemove("installer.prx");
	sceIoRemove("Rebootex.prx");
}

int compare_file_buffer(const char *path, void *file_buf, int size) 
{
	SceUID fd = -1;
	int ret;
	SceIoStat srcstat;
	const unsigned char *expected = file_buf;

	ret = sceIoGetstat(path, &srcstat);
	
	if (ret != 0) {
		goto not_equal;
	}

	if (!FIO_S_ISREG(srcstat.st_mode) || srcstat.st_size != size) {
		goto not_equal;
	}

	ret = sceIoOpen(path, PSP_O_RDONLY, 0777);

	if (ret < 0) {
		goto not_equal;
	}

	fd = ret;

	while (size > 0) {
		unsigned int count = (unsigned int)size;
		if (count > sizeof(g_buf))
			count = sizeof(g_buf);
		ret = sceIoRead(fd, g_buf, count);
		if (ret != (int)count || memcmp(g_buf, expected, count)) {
			goto not_equal;
		}
		expected += count;
		size -= ret;
	}

	ret = sceIoRead(fd, g_buf, 1);
	return sceIoClose(fd) < 0 || ret != 0;

not_equal:
	if (fd >= 0)
		sceIoClose(fd);

	return 1;
}

int write_file(const char *path, unsigned char *buf, int size)
{
	SceUID fd;
	int ret;

	fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);

	if (fd < 0) {
		goto error;
	}

	ret = sceIoWrite(fd, buf, size);

	if (ret != size) {
		goto error;
	}

	return sceIoClose(fd) < 0 ? -1 : 0;
error:
	if (fd >= 0)
		sceIoClose(fd);

	return -1;
}

int smart_write_file(const char *path, unsigned char *buf, int size)
{
	int ret;

	if (!disable_smart) {
		ret = compare_file_buffer(path, buf, size);

		if (ret == 0) {
			return 0;
		}
	}

	printf("Writing %s...", path);
	ret = write_file(path, buf, size);

	if (ret == 0) {
		printf("OK\n");
	}

	return ret;
}

void init_flash()
{
	int ret;
   
	ret = sceIoUnassign("flash0:");

	while(ret < 0) {
		ret = sceIoUnassign("flash0:");
		sceKernelDelayThread(500000);
	}

	sceIoAssign("flash0:", "lflash0:0,0", "flashfat0:", 0, NULL, 0);
	sceIoUnassign("flash1:");
	sceIoAssign("flash1:", "lflash0:0,1", "flashfat1:", 0, NULL, 0);
}

void usage(void)
{
	printf(VERSION_STR " - based on PRO-C by Team PRO\n");
#ifdef PROX_NATIVE_RESIDENT_QUERY
	printf("Build: " PROX_RESIDENT_BUILD_ID "\n");
#endif
}

struct InstallList {
	u8 *buf;
	uint *size;
	char *dst;
};

struct InstallList g_file_lists[] = {
	{ systemctrl, &size_systemctrl, PATH_SYSTEMCTRL, },
	{ vshctrl, &size_vshctrl, PATH_VSHCTRL, },
	{ galaxy, &size_galaxy, PATH_GALAXY, },
	{ stargate, &size_stargate, PATH_STARGATE, },
	{ NULL, NULL, PATH_MARCH33, },
	{ inferno, &size_inferno, PATH_INFERNO, },
	{ usbdevice, &size_usbdevice, PATH_USBDEVICE, },
	{ popcorn, &size_popcorn, PATH_POPCORN, },
	{ satelite, &size_satelite, PATH_SATELITE, },
	{ recovery, &size_recovery, PATH_RECOVERY, },
};

static const char *g_old_cfw_files[] = {
	"flash0:/kd/systemctrl.prx",
	"flash0:/kd/vshctrl.prx",
	"flash0:/kd/galaxy.prx",
	"flash0:/kd/stargate.prx",
	"flash0:/kd/march33.prx",
	"flash0:/kd/usbdevice.prx",
	"flash0:/vsh/module/satelite.prx",
};

#ifdef PROX_NATIVE_RESIDENT_QUERY
static int finalize_resident_install(void)
{
	int result = -1;
	if (sceIoSync("flash0:", 0) < 0)
		goto restore_flash;
	for (unsigned int i=0; i<NELEMS(g_file_lists); ++i) {
		const struct InstallList *part = &g_file_lists[i];
		if (compare_file_buffer(part->dst, part->buf, *part->size)) {
			printf("Installed module verification failed: %s\n", part->dst);
			goto restore_flash;
		}
	}
	printf("Cleaning old PRO-X updater modules...\n");
	int retired = prox_resident_retire(PROX_RESIDENT_BUILD_ID, PROX_RESIDENT_IMAGE_SIZE,
	                                   PROX_RESIDENT_IMAGE_DIGEST);
	if (retired < 0) {
		printf("Flash cleanup incomplete. The installed files were retained.\n");
	} else {
		printf("Removed %d old updater module(s).\n", retired);
		result = 0;
	}

restore_flash:
	if (prox_resident_restore_flash0() < 0) {
		printf("Could not sync and restore flash0 read-only access.\n");
		return -1;
	}
	return result;
}
#endif

int install_cfw(const char *installer_path)
{
	int ret, i;

#if defined(CONFIG_660) || defined(CONFIG_661)
	if((psp_fw_version == FW_660) || (psp_fw_version == FW_661)) {
		g_file_lists[4].buf = march33_660;
		g_file_lists[4].size = &size_march33_660;
	}
#endif

#ifdef CONFIG_639
	if(psp_fw_version == FW_639) {
		g_file_lists[4].buf = march33;
		g_file_lists[4].size = &size_march33;
	}
#endif

#ifdef CONFIG_635
	if(psp_fw_version == FW_635) {
		g_file_lists[4].buf = march33;
		g_file_lists[4].size = &size_march33;
	}
#endif

#ifdef CONFIG_620
	if (psp_fw_version == FW_620) {
		g_file_lists[4].buf = march33_620;
		g_file_lists[4].size = &size_march33_620;
	}
#endif

#ifdef PROX_NATIVE_RESIDENT_QUERY
	uint32_t module_sizes[NELEMS(g_file_lists) + 1];
	unsigned int module_count = NELEMS(g_file_lists);
	for (i = 0; i < NELEMS(g_file_lists); ++i)
		module_sizes[i] = *g_file_lists[i].size;
#ifndef PROX_RESIDENT_BUILTIN_COMPLETION
	unsigned char completion[PROX_COMPLETION_STORE_BYTES];
	int provision_completion = prox_resident_completion_prepare(installer_path, completion);
	if (provision_completion < 0) {
		printf("Original completion resource verification failed. No firmware write started.\n");
		return -1;
	}
	if (provision_completion)
		module_sizes[module_count++] = PROX_COMPLETION_STORE_BYTES;
#endif
	if (prox_resident_capacity_for_cleanup(installer_path, module_sizes, module_count) < 0)
		return -1;
	printf("Checking for obsolete PRO-X updater modules before installing...\n");
	int cleaned = prox_resident_cleanup_before_install(PROX_RESIDENT_BUILD_ID);
	if (cleaned == -2) {
		printf("Pre-install cleanup skipped: installed worker could not be identified.\n");
	} else if (cleaned < 0) {
		printf("Pre-install cleanup could not finish safely. CFW modules were not written.\n");
		return -1;
	} else {
		printf("Removed %d old updater module(s) before installing.\n", cleaned);
	}
	if (prox_resident_capacity_ready(installer_path, module_sizes, module_count) < 0)
		return -1;
	init_flash();
#ifndef PROX_RESIDENT_BUILTIN_COMPLETION
	if (provision_completion && prox_resident_completion_install(completion) < 0) {
		printf("Original completion resource could not be stored. CFW modules were not written.\n");
		return -1;
	}
	if (provision_completion)
		printf("Original completion resource verified and stored.\n");
#endif
	if (prox_provision_resident_image() < 0) {
		printf("Resident worker verification failed. CFW modules were not written.\n");
		return -1;
	}
#else
	(void)installer_path;
#endif

	if(disable_smart) {
		sceIoRemove("flash1:/config.se");
	}

	for(i=0; i<NELEMS(g_old_cfw_files); ++i) {
		sceIoRemove(g_old_cfw_files[i]);
	}

	for(i=0; i<NELEMS(g_file_lists); ++i) {
		ret = smart_write_file(g_file_lists[i].dst, g_file_lists[i].buf, *g_file_lists[i].size);

		if (ret != 0)
			goto exit;
	}

	// per model install goes here:
	switch(psp_model) {
		case PSP_GO:
			break;
		case PSP_4000:
			break;
		case PSP_3000:
			break;
		case PSP_2000:
			break;
		case PSP_1000:
			break;
	}

#ifdef PROX_NATIVE_RESIDENT_QUERY
	return finalize_resident_install();
#else
	return 0;
#endif

exit:
	printf("\nWrite file error (0x%08x)! Install aborted.\n", ret);

	return -1;
}

int compare_file(const char *src, const char *dst)
{
	SceUID fd = -1, fdd = -1;
	int ret, ret2;
	SceIoStat srcstat, dststat;

	ret = sceIoGetstat(src, &srcstat);

	if (ret != 0) {
		goto not_equal;
	}

	ret = sceIoGetstat(dst, &dststat);

	if (ret != 0) {
		goto not_equal;
	}

	if (dststat.st_size != srcstat.st_size) {
		goto not_equal;
	}

	ret = sceIoOpen(src, PSP_O_RDONLY, 0777);

	if (ret < 0) {
		goto not_equal;
	}

	fd = ret;

	ret = sceIoOpen(dst, PSP_O_RDONLY, 0777);

	if (ret < 0) {
		goto not_equal;
	}

	fdd = ret;
	ret = sizeof(g_buf);
	ret = sceIoRead(fd, g_buf, ret);

	while (ret > 0) {
		ret2 = sceIoRead(fdd, g_buf2, ret);

		if (ret2 != ret) {
			goto not_equal;
		}

		if (memcmp(g_buf, g_buf2, ret)) {
			goto not_equal;
		}

		ret = sceIoRead(fd, g_buf, ret);
	}

	if (ret < 0) {
		goto not_equal;
	}

	sceIoClose(fd);
	sceIoClose(fdd);

	return 0;

not_equal:
	if (fd >= 0)
		sceIoClose(fd);

	if (fdd >= 0)
		sceIoClose(fdd);

	return 1;
}

int copy_file(const char *src, const char *dst)
{
	SceUID fd = -1, fdw = -1;
	int ret;

	ret = sceIoOpen(src, PSP_O_RDONLY, 0777);

	if (ret < 0) {
		goto error;
	}

	fd = ret;

	ret = sceIoOpen(dst, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);

	if (ret < 0) {
		goto error;
	}

	fdw = ret;
	ret = sizeof(g_buf);
	ret = sceIoRead(fd, g_buf, ret);

	while (ret > 0) {
		ret = sceIoWrite(fdw, g_buf, ret);

		if (ret < 0) {
			goto error;
		}

		ret = sceIoRead(fd, g_buf, ret);
	}

	if (ret < 0) {
		goto error;
	}

	sceIoClose(fd);
	sceIoClose(fdw);

	return 0;

error:
	sceIoClose(fd);
	sceIoClose(fdw);

	return ret;
}

int is_file_exist(const char *path)
{
	SceIoStat stat;
	int ret;

	ret = sceIoGetstat(path, &stat);

	return ret == 0 ? 1 : 0;
}

int is_permanent_patch_installed(void)
{
	if(psp_fw_version != FW_620) {
		return 0;
	}

	if(!is_file_exist(VSHORIG)) {
		return 0;
	}

	if(0 == compare_file(VSHMAIN, VSHORIG)) {
		return 0;
	}

	return 1;
}

void uninstall_permanent_patch(void)
{
	int ret;

	do {
		ret = sceIoRemove(VSHMAIN);

		if(ret != 0) {
			printf("Delete %s failed\n", VSHMAIN);
			sceKernelDelayThread(1000000L);
		}
	} while(ret != 0);

	do {
		ret = copy_file(VSHORIG, VSHMAIN);

		if(ret != 0) {
			printf("Copy %s to %s failed 0x%08X\n", VSHORIG, VSHMAIN, ret);
			sceKernelDelayThread(1000000L);
		}
	} while(ret != 0);

	do {
		ret = sceIoRemove(VSHORIG);

		if(ret != 0) {
			printf("Delete %s failed\n", VSHTEMP);
			sceKernelDelayThread(1000000L);
		}
	} while(ret != 0);

	sceIoRemove(VSHTEMP);
}

int uninstall_cfw(void)
{
	int ret;

	sceIoRemove("flash1:/config.se");

	int i; for(i=0; i<NELEMS(g_file_lists); ++i) {
		printf("Removing %s...", g_file_lists[i].dst);
		ret = sceIoRemove(g_file_lists[i].dst);

		if(ret == 0 || ret == 0x80010002) {
			printf("OK\n");
		} else {
			printf("failed(0x%08X)\n", ret);
		}
	}

	// per model uninstall goes here:
	switch(psp_model) {
		case PSP_GO:
			break;
		case PSP_4000:
			break;
		case PSP_3000:
			break;
		case PSP_2000:
			break;
		case PSP_1000:
			break;
	}

	if(is_permanent_patch_installed()) {
		printf("Uninstalling permanent patch...");
		uninstall_permanent_patch();
		printf("OK\n");
	}

	return 0;
}

/**
 * mode: 0 - OFW mode, 1 - CFW mode
 */
void start_reboot(int mode)
{
	int modid, ret;
	int delay = 0;
	char modpath[256];

	ret=prox_ota_reboot_path(modpath);
	if (ret < 0) { printf("Invalid staged reboot path.\n"); return; }
	if (!ret) strcpy(modpath,"rebootex.prx");
	modid = kuKernelLoadModule(modpath, 0, 0);

	if (modid >= 0) {
		ret = sceKernelStartModule(modid, sizeof(mode), &mode, 0, NULL);

		if (ret < 0) {
			printf("start module error 0x%08x\n", ret);
			delay = 5000000;
		}
	} else {
		printf("load module error 0x%08x\n", modid);
		delay = 5000000;
	}

	cleanup_exit();
	sceKernelDelayThread(delay);
	sceKernelExitGame();
}

static void wait_for_fresh_cross(void)
{
	SceCtrlData ctl;
	sceCtrlReadBufferPositive(&ctl, 1);
	while (ctl.Buttons & PSP_CTRL_CROSS) {
		sceKernelDelayThread(50000);
		sceCtrlReadBufferPositive(&ctl, 1);
	}
	while (!(ctl.Buttons & PSP_CTRL_CROSS)) {
		sceKernelDelayThread(50000);
		sceCtrlReadBufferPositive(&ctl, 1);
	}
}

int main(int argc, char *argv[])
{
	int ret = 0;
	struct SceIoStat stat;
	SceCtrlData ctl;
	u32 key;
	int ota_mode=0;

	memset(&stat, 0, sizeof(stat));
	pspDebugScreenInit();
	psp_fw_version = sceKernelDevkitVersion();

#ifdef CONFIG_620
	if(psp_fw_version == FW_620) {
		goto version_OK;
	}
#endif

#ifdef CONFIG_635
	if(psp_fw_version == FW_635) {
		goto version_OK;
	}
#endif

#ifdef CONFIG_639
	if(psp_fw_version == FW_639) {
		goto version_OK;
	}
#endif
	
#if defined(CONFIG_660) || defined(CONFIG_661)
	if((psp_fw_version == FW_660) || (psp_fw_version == FW_661)) {
		goto version_OK;
	}
#endif
	
	printf("Sorry. This program doesn't support your FW(0x%08X).\n", (uint)psp_fw_version);
	goto exit;
	
version_OK:
	psp_model = kuKernelGetModel();
#ifdef PROX_NATIVE_RESIDENT_QUERY
	if (psp_fw_version != FW_661 || psp_model != 1 ||
		prox_ota_begin(argc, argv, psp_fw_version, psp_model) != 0) {
		printf("Use the manual resident diagnostic on a supported 6.61 PSP-2000.\n");
		goto exit;
	}
#else
	ota_mode=prox_ota_begin(argc,argv,psp_fw_version,psp_model);
	if (ota_mode < 0) goto exit;
#endif
	scePowerSetClockFrequency(333, 333, 166);
#ifndef PROX_NATIVE_RESIDENT_QUERY
	init_flash();
#endif
	usage();

	printf("Press X to install CFW.\n");
	if (!ota_mode) {
		printf("Press Triangle to uninstall CFW.\n");
		printf("Hold L to reinstall CFW.\n");
	} else printf("Verified update: X installs, R exits. Settings are preserved.\n");
	printf("Press R to exit.\n");

	sceCtrlReadBufferPositive(&ctl, 1);
	key = ctl.Buttons;
	/* A held launch-confirmation X is not another installation confirmation. */
	while (ota_mode && (key & (PSP_CTRL_CROSS|PSP_CTRL_RTRIGGER|PSP_CTRL_TRIANGLE|PSP_CTRL_LTRIGGER))) {
		sceKernelDelayThread(50000); sceCtrlReadBufferPositive(&ctl,1); key=ctl.Buttons;
	}

	while (0 == (key & (PSP_CTRL_CROSS | PSP_CTRL_RTRIGGER | (ota_mode ? 0 : PSP_CTRL_TRIANGLE)))) {
		sceKernelDelayThread(50000);
		sceCtrlReadBufferPositive(&ctl, 1);
		key = ctl.Buttons;
	}

	if (key & PSP_CTRL_RTRIGGER) {
		printf("Exiting...\n");
		cleanup_exit();
		prox_ota_close();
		sceKernelDelayThread(100000);
		sceKernelExitGame();
		return 0;
	}

	switch(psp_model) {
		case PSP_GO:
			printf("PSP GO BRITE Detected ....\n");
			break;
		case PSP_9000:
			printf("PSP BRITE 3000(09g) Detected ....\n");
			break;
		case PSP_7000:
			printf("PSP BRITE 3000(07g) Detected ....\n");
			break;
		case PSP_4000:
			printf("PSP BRITE 3000(04g) Detected ....\n");
			break;
		case PSP_3000:
			printf("PSP BRITE 3000 Detected ....\n");
			break;
		case PSP_2000:
			printf("PSP SLIM 2000 Detected ....\n");
			break;
		case PSP_1000:
			printf("PSP FAT 1000 Detected ....\n");
			break;
		case PSP_11000:
			printf("PSP STREET E1000 Detected ....\n");
			break;
		default:
			printf("Unknown PSP model 0%dg\n", psp_model+1);
			break;
	}

	sceCtrlReadBufferPositive(&ctl, 1);

	if (!ota_mode && (ctl.Buttons & PSP_CTRL_LTRIGGER)) {
		disable_smart = 1;
	}

	if (key & PSP_CTRL_CROSS) {
		if (ota_mode && prox_ota_before_write() < 0) {
			printf("OTA preflight failed. No firmware write started.\n"); goto exit;
		}
#ifdef PROX_NATIVE_RESIDENT_QUERY
		if (scePowerLock(0) < 0) {
			printf("Could not lock power. No firmware write started.\n");
			goto exit;
		}
#endif
		ret = install_cfw(argc > 0 ? argv[0] : NULL);
#ifdef PROX_NATIVE_RESIDENT_QUERY
		scePowerUnlock(0);
#endif
		if (ota_mode) prox_ota_result(ret);

		if (ret == 0) {
			if (ota_mode && prox_ota_complete() < 0) {
				printf("Keep the stage and matching recovery files; storage update needs recovery.\n"); goto exit;
			}
			prox_ota_close();
			printf(" Completed.\nPress X to start CFW.\n");

			wait_for_fresh_cross();

			printf("Now reboot to " VERSION_STR " :)\n");
			prox_ota_close();
			start_reboot(1);
		}
	} else if (key & PSP_CTRL_TRIANGLE) {
#ifdef PROX_NATIVE_RESIDENT_QUERY
		init_flash();
#endif
		ret = uninstall_cfw();
		printf("Now reboot to OFW :)\n");
		sceKernelDelayThread(1000000);
		start_reboot(0);
	}

exit:
	prox_ota_close();
	printf("Press X to exit.\n");

	wait_for_fresh_cross();

	cleanup_exit();
	sceKernelExitGame();

	return 0;
}
