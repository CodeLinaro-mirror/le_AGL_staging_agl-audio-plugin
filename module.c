/*
 * module-agl-audio -- PulseAudio module for providing audio routing support
 * (forked from "module-murphy-ivi" - https://github.com/otcshare )
 * Copyright (c) 2012, Intel Corporation.
 * Copyright (c) 2016, IoT.bzh
 * Copyright (c) 2016-2017, 2021 The Linux Foundation. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU Lesser General Public License,
 * version 2.1, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program; if not, write to the
 * Free Software Foundation, Inc., 51 Franklin St - Fifth Floor, Boston,
 * MA 02110-1301 USA.
 *
 */

/* Load the module with :
$ pulseaudio --system --dl-search-path=/mypath
$ pactl load-module mypamodule
 (PS : /mypath must be world-readable, because PulseAudio drops
  its own privileges after initial startup)
*/

 /* THIS IS PROVIDED BY "pulseaudio-module-devel" package */

#include <pulsecore/pulsecore-config.h>	/* required for "module.h" */
#include <pulsecore/module.h>
#include <pulsecore/modargs.h>		/* for "pa_modargs" */

#include "userdata.h"			/* for "struct userdata" */
#include "config.h"			/* for "agl_config_...()" */
#include "utils.h"			/* for "struct agl_null_sink", "agl_utils_create_null_sink()"... */
#include "loopback.h"			/* for "struct agl_loopback/loopnode" */
#include "zone.h"			/* for "struct agl_zoneset" */
#include "node.h"			/* for "struct agl_nodeset" */
#include "audiomgr.h"			/* for "struct agl_audiomgr" */
#include "routerif.h"			/* for "struct agl_routerif" */
#include "router.h"			/* for "struct agl_router" */
#include "discover.h"			/* for "struct agl_discover" */
#include "tracker.h"			/* for "struct agl_tracker" */
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ctype.h>
#include <stdlib.h>
#ifdef ENABLE_VAPM
#include "agl_vapm.h"
#endif

#include <linux/version.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5,15,0)
#define KERNEL_515
#endif

#ifndef DEFAULT_CONFIG_DIR
#define DEFAULT_CONFIG_DIR "/etc/pulse"
#endif

#ifndef DEFAULT_CONFIG_FILE
#ifdef ENABLE_AR
#define DEFAULT_CONFIG_FILE "pulseaudio-agl-ar.cfg"
#else
#define DEFAULT_CONFIG_FILE "pulseaudio-agl.cfg"
#endif
#endif

PA_MODULE_VERSION(PACKAGE_VERSION);

/* VALID ARGUMENTS */

static const char* const valid_modargs[] = {
	"config_dir",
	"config_file",
	"null_sink_name",
	"audiomgr_socktype",
	"audiomgr_address",
	"audiomgr_port",
	NULL
};

#define CARD_STATUS_NONE   -1
#define CARD_STATUS_OFFLINE 0
#define CARD_STATUS_ONLINE  1
pthread_t thread;

void pa__done (pa_module *m);
int pa__init (pa_module *m);

void *work_thread(void *arg){
    FILE *fp;
    char *sndcard_state = "";
	int status = CARD_STATUS_NONE;
	int pre_status = CARD_STATUS_ONLINE;
	struct stat buf;
	void* hook_data;
	void* slot_data;
	void* call_data;
#ifdef KERNEL_515
	char scan_buf[10];
    int card_status = 0;
	fp = open("/sys/kernel/snd_card/card_state", O_RDONLY);
#else
	fp = open("/proc/asound/card0/state", O_RDONLY);
#endif
	if (fp < 0){
        pa_log("Failed to open snd card ");
		goto fail;
	}

    pa_module * m = (pa_module *)arg;
    while (1) {
#ifdef KERNEL_515
        pa_log("KERNEL_515");
        memset(scan_buf ,0 ,sizeof(scan_buf));
        read(fp, scan_buf, 10);
        lseek(fp, 0L, SEEK_SET);
        sscanf(scan_buf, "%d", &card_status);

        pa_log("card status %d\n",card_status);
        if (card_status == 0) {
            status = CARD_STATUS_OFFLINE;
        } else if (card_status == 1) {
            status = CARD_STATUS_ONLINE;
        } else {
            pa_log_info("unknown state, %d", status);
        }
#else
        if (fstat(fp, &buf) < 0) {
            pa_log("Sound card file fstat wrong");
            goto fail;
        }

        off_t pos = lseek(fp, 0, SEEK_CUR);
        off_t avail = buf.st_size - pos;
        if (avail <= 0) {
            pa_log( "avail ERROR%ld", avail);
            goto fail;
        }

        sndcard_state = (char *)calloc(avail+1, sizeof(char));
        if (!sndcard_state) {
            pa_log("calloc fail");
            goto fail;
        }
        ssize_t bytes = read(fp, sndcard_state, avail);
        if (bytes <= 0){
            pa_log("read fail, bytes = %d", bytes);
            goto fail;
        }

        while (bytes && isspace(*(sndcard_state+bytes-1))) {
            *(sndcard_state + bytes - 1) = '\0';
            --bytes;
        }
        lseek(fp, 0, SEEK_SET);

        if (strstr(sndcard_state, "OFFLINE")) {
            status = CARD_STATUS_OFFLINE;
        } else if (strstr(sndcard_state, "ONLINE")) {
            status = CARD_STATUS_ONLINE;
        } else {
            pa_log_info("unknown state, %d", status);
        }
#endif
        if (status == pre_status) {
            /* nothing change,,no action*/
        } else if (status == CARD_STATUS_OFFLINE) {
            //ssr down. need stop current stream
            pa_log_info("sound card status change to offline");
            pre_status = status;
            pa__done (m);
        } else if (status == CARD_STATUS_ONLINE) {
            pa_log_info("sound card status change to online");
            pre_status = status;
            pa__init (m);
        }
        usleep(100000);
    }

fail:
   pthread_exit(0);
}

int thread_for_ssr(pa_module *m){

    /* Create workerThread for snd card state reading */
    int ret = 0 ;
	pa_log ("Enter pthread_create");
	ret = pthread_create(&thread, (const pthread_attr_t *) NULL,
                                  work_thread, (void*)m);
	if (ret) {
        pa_log_info("Failed to create worker thread for snd card %d",ret);
    }
    return ret;
}
 /* INITIALIZATION FUNCTION */

int pa__init (pa_module *m)
{
	pa_log ("Initializing \"pulseaudio-agl\" module");

	struct userdata *u = NULL;
	pa_modargs      *ma = NULL;	/* will contain module arguments */
	const char      *cfgdir;
	const char      *cfgfile;
	const char      *nsnam;		/* NULL sink name (default = "null.agl") */
	const char      *amsocktype;	/* Optional external routing daemon: socket type ("unix"/"tcp") */
	const char      *amaddr;	/* Optional external routing daemon: socket address (path/ip address) */
	const char      *amport;	/* Optional external routing daemon: socket port ("tcp" type only) */
	const char	*cfgpath;
	char buf[4096];

	pa_assert (m);

	 /* treat module arguments */

	ma = pa_modargs_new (m->argument, valid_modargs);

	cfgdir     = pa_modargs_get_value (ma, "config_dir", DEFAULT_CONFIG_DIR);
	cfgfile    = pa_modargs_get_value (ma, "config_file", DEFAULT_CONFIG_FILE);
	nsnam      = pa_modargs_get_value (ma, "null_sink_name", NULL);
	amsocktype = pa_modargs_get_value (ma, "audiomgr_socktype", NULL);
	amaddr     = pa_modargs_get_value (ma, "audiomgr_address", NULL);
	amport     = pa_modargs_get_value (ma, "audiomgr_port", NULL);

	pa_log ("cfgdir : %s", cfgdir);
	pa_log ("cfgfile : %s", cfgfile);

	 /* initialize "stamp" incremental integer to 0 */

	agl_utils_init_stamp ();

	 /* initialize userdata */

	u = pa_xnew0 (struct userdata, 1);
	u->core      = m->core;
	u->module    = m;
	u->nsnam     = pa_xstrdup (nsnam) ;
	u->zoneset   = agl_zoneset_init (u);
	u->nodeset   = agl_nodeset_init (u);
	u->audiomgr  = agl_audiomgr_init (u);
	u->routerif  = agl_routerif_init (u, amsocktype, amaddr, amport);
	u->router    = agl_router_init (u);
	u->discover  = agl_discover_init (u);
	u->tracker   = agl_tracker_init (u);
#ifdef ENABLE_VAPM
	u->vapm      = agl_vapm_init (u);
#endif

	m->userdata = u;

	 /* apply the config file */

	cfgpath = agl_config_file_get_path (cfgdir, cfgfile, buf, sizeof(buf));
	agl_config_parse_file (u, cfgpath);

	 /* really initialize the module's core logic */

	agl_tracker_synchronize (u);

	agl_snd_card_utils_init (u);

#ifdef ENABLE_VAPM
	agl_vapm_create_fe_service (u);
#endif
	 /* end */

	//start threadloop to monitor soundcard, when offline call unlink

	int ret = thread_for_ssr(m);
	if (ret !=0 )
		pa_log ("Error ret = %d",ret);

	pa_modargs_free (ma);

	return 0;
}


 /* CLOSEUP FUNCTION */
void pa__done (pa_module *m)
{
	pa_log ("Closing \"pulseaudio-agl\" module");

	struct userdata *u;

	pa_assert (m);

	if (u = m->userdata) {
#ifdef ENABLE_VAPM
		agl_vapm_done (u);
#endif
		agl_tracker_done (u);
		agl_discover_done (u);
		agl_router_done (u);
		agl_routerif_done (u);
		agl_audiomgr_done (u);
		agl_nodeset_done (u);
		agl_zoneset_done (u);
		agl_snd_card_utils_done (u);
		pa_xfree (u->nsnam);
		pa_xfree (u);
	}
}