/**
 * Copyright 2023 Comcast Cable Communications Management, LLC
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdbool.h>
#include <string.h>
#include <libgen.h>
#include <sys/stat.h>

#include "rdm_types.h"
#include "rdm.h"
#include "rdm_utils.h"
#include "rdm_jsonquery.h"
#include "rdm_downloadutils.h"
#include "rdm_download.h"
#include "rdm_downloadverapp.h"
#ifndef GTEST_ENABLE
#include <system_utils.h>
#else
#include "unittest/mocks/system_utils.h"
#endif

static INT32 rdmEmptyFolderIfNotSymlink(const CHAR *path)
{
    struct stat path_stat;
    CHAR mutable_path[RDM_APP_PATH_LEN];
    size_t path_len;

    if (path == NULL) {
        return RDM_FAILURE;
    }

    if (lstat(path, &path_stat) == 0 && S_ISLNK(path_stat.st_mode)) {
        RDMDebug("Skipping cleanup of symlink path: %s\n", path);
        return RDM_SUCCESS;
    }

    path_len = strlen(path);
    if (path_len >= sizeof(mutable_path)) {
        RDMError("Path too long to empty folder\n");
        return RDM_FAILURE;
    }
    memcpy(mutable_path, path, path_len + 1);

    return emptyFolder(mutable_path);
}

static INT32 rdmDownloadCheckFs(RDMAPPDetails *pRdmAppDet)
{
    INT32 status = RDM_SUCCESS;
    INT32 found = 0;
    CHAR tmp_file[RDM_APP_PATH_LEN];

    /* check we are able to remove the file as well.
       Sometimes, corrupted disk don't allow us to delete a file */
    if(!checkFileSystem(pRdmAppDet->app_mnt)) {
        RDMError("%s is not in working condition.\n", pRdmAppDet->app_mnt);
        return RDM_FAILURE;
    }
    else {
        RDMInfo("%s disk check is fine\n", pRdmAppDet->app_mnt);
    }

    found = findPFile(pRdmAppDet->app_mnt, pRdmAppDet->pkg_name, tmp_file);
    if(found) {
        RDMInfo("%s already downloaded on secondary storage. So skip the download and validate the package.\n", pRdmAppDet->app_name);
        pRdmAppDet->dwld_status = 1;
	snprintf(pRdmAppDet->app_dwnl_filepath,  sizeof(pRdmAppDet->app_dwnl_filepath), "%s", tmp_file);
    }
    else {
        UINT32 fs_freespace = 0;
        INT32  fs_status = RDM_SUCCESS;

        fs_status = rdmEmptyFolderIfNotSymlink(pRdmAppDet->app_dwnl_path);
        if(fs_status) {
            RDMDebug("Failed to empty the folder: %s\n", pRdmAppDet->app_dwnl_path);
        }

        fs_status = rdmEmptyFolderIfNotSymlink(pRdmAppDet->app_home);
        if(fs_status) {
            RDMDebug("Failed to empty the folder: %s\n", pRdmAppDet->app_home);
        }

        fs_freespace = getFreeSpace(pRdmAppDet->app_mnt);
        if(fs_freespace > pRdmAppDet->app_size_mb) {
            RDMInfo("secondary storage scratchpad will be used for App download\n");
        }
        else {
            RDMError("Not enough space available for App download on %s. Downloading the App on tmp dir.\n", APP_MOUNT_PATH);
            return RDM_FAILURE;
        }
    }
    return status;
}

static VOID rdmDownloadUpdateDef(RDMAPPDetails *pRdmAppDet)
{
    snprintf(pRdmAppDet->app_mnt, RDM_APP_PATH_LEN, "%s", APPLN_HOME_PATH_DEF);
    snprintf(pRdmAppDet->app_home, RDM_APP_PATH_LEN, "%s/%s", APPLN_HOME_PATH_DEF, pRdmAppDet->app_name);
    snprintf(pRdmAppDet->app_dwnl_path, RDM_APP_PATH_LEN, "%s/rdm/downloads/%s", APPLN_HOME_PATH_DEF, pRdmAppDet->app_name);
    snprintf(pRdmAppDet->app_dwnl_info, RDM_APP_PATH_LEN, "%s", RDM_DL_INFO_BR);
}

/***************************************************************************************************
*   Function Name    :    rdmDownloadApp
*   Description      :    Dowloads the packages given as input and updates the status in
*                         rdmDownloadInfo.txt
*   Input(s)         :    pRdmAppDet - Contains all Info about the package to be downloaded
*   Output           :    pDLStatus- Download status of the package
*                         status   - Download status of the package
***************************************************************************************************/
INT32 rdmDownloadApp(RDMAPPDetails *pRdmAppDet, INT32 *pDLStatus)
{
    INT32 status = RDM_SUCCESS;
    CHAR *rdm_status = "FAILURE";
    CHAR *DLInfoPath = NULL;
    CHAR *DLInfoFile = NULL;
    INT32 DLInfoStatus = RDM_SUCCESS;

    if (pRdmAppDet == NULL || pDLStatus == NULL) {
        RDMError("Invalid download parameters\n");
        return RDM_FAILURE;
    }

    *pDLStatus = RDM_DL_PARAMERR;
    size_t app_name_len = strnlen(pRdmAppDet->app_name, sizeof(pRdmAppDet->app_name));
    if (app_name_len == 0 || app_name_len == sizeof(pRdmAppDet->app_name) ||
        strchr(pRdmAppDet->app_name, '/') != NULL ||
        strcmp(pRdmAppDet->app_name, ".") == 0 ||
        strcmp(pRdmAppDet->app_name, "..") == 0) {
        RDMError("Invalid application name; refusing filesystem operations\n");
        return RDM_FAILURE;
    }

    *pDLStatus = RDM_DL_NOERROR;

    RDMInfo("Downloading %s...\n", pRdmAppDet->app_name);

#ifdef L2_TEST_ENABLED    
    pRdmAppDet->bFsCheck = 1;
#endif

    if(pRdmAppDet->bFsCheck) {
        INT32 fs_status = RDM_SUCCESS;

        fs_status = rdmDownloadCheckFs(pRdmAppDet);
        if(fs_status) {
            rdmDownloadUpdateDef(pRdmAppDet);
            RDMWarn("%s is not in working condition.\n", APP_MOUNT_PATH);
            if (rdmEmptyFolderIfNotSymlink(pRdmAppDet->app_dwnl_path) != RDM_SUCCESS ||
                rdmEmptyFolderIfNotSymlink(pRdmAppDet->app_home) != RDM_SUCCESS) {
                RDMError("Unable to prepare default download paths\n");
                *pDLStatus = RDM_DL_MISC;
                return RDM_FAILURE;
            }
        }
        else {
            RDMInfo("%s Disk check is fine\n", APP_MOUNT_PATH);
        }
    }
    RDMInfo("HOME PATH for APP = %s\n", pRdmAppDet->app_home);

    /*Clearing pkg type for the usb thunder plugin download*/
    if(pRdmAppDet->is_usb == 1){
        strncpy(pRdmAppDet->pkg_type, "\0", sizeof(pRdmAppDet->pkg_type));
    }

    if (pRdmAppDet->is_versioned_app &&
        !pRdmAppDet->is_versioned &&
        !pRdmAppDet->is_usb) {
        RDM_CPE_CHECK_CONTEXT check_context = {0};

        if (rdmDwnlCPEMetadataCheck(pRdmAppDet, &check_context) == RDM_SUCCESS) {
            CHAR package_file[RDM_APP_PATH_LEN] = {0};
	    if (findPFile(pRdmAppDet->app_mnt, pRdmAppDet->pkg_name, package_file)) {
                pRdmAppDet->dwld_status = 1;
		snprintf(pRdmAppDet->app_dwnl_filepath,sizeof(pRdmAppDet->app_dwnl_filepath), "%s",package_file);
                RDMInfo("Installed version matches and package is available - reusing package through normal signature validation\n");
            } else {
                pRdmAppDet->dwld_status = 0;
                RDMInfo("Installed version matches but package is unavailable - continuing with normal download flow\n");
            }
       }
    }
    if(pRdmAppDet->is_versioned) {
        status = rdmDownloadVerApp(pRdmAppDet);
	if(status == RDM_SUCCESS) {
	    rdm_status = "SUCCESS";
	}
    }

    /* Plugin installation */
    else if(!strcmp(pRdmAppDet->pkg_type, "plugin")){
        status = rdmPackageMgr(pRdmAppDet);
        if(status == RDM_SUCCESS) {
            rdm_status = "SUCCESS";
        }
    }

    /* Legacy app installation */
    else {
        INT32 count = 0;
        while(count < RDM_RETRY_COUNT) {
            *pDLStatus = rdmDownloadMgr(pRdmAppDet);
            if(*pDLStatus == RDM_DL_NOERROR) {
                RDMInfo("rdmDownloadMgr is sucess\n");
                rdm_status = "SUCCESS";
                break;
            }

            rdmDwnlUnInstallApp(pRdmAppDet->app_dwnl_path, pRdmAppDet->app_home);
            count++;
        }
    }

    /* Keeps the meta-data about the Apps in following format in /opt/persistent/rdmDownloadInfo.txt
       Meta data contains App Name, Package Name, App Home path, App Size, Download Status */

    /*Creating the path for storing Package info if it doesn't exist*/
    DLInfoFile = strndup (pRdmAppDet->app_dwnl_info, strlen(pRdmAppDet->app_dwnl_info));
    if (DLInfoFile != NULL){

        DLInfoPath = dirname(DLInfoFile); 
        if(createDir(DLInfoPath) != RDM_SUCCESS) {
            RDMWarn("Unable to create the package info path: %s !\n", DLInfoPath);
            DLInfoStatus = RDM_FAILURE;
        }
        else{
            RDMInfo("Package info path %s exists\n", DLInfoPath);
        }
    }

    /*If the rdmDownloadInfo.txt file doesn't exist, it will be created*/
    if(DLInfoStatus == RDM_SUCCESS) {
        char tmpfile[512];
        snprintf(tmpfile, sizeof(tmpfile), "%s.tmp", pRdmAppDet->app_dwnl_info);
        FILE *fp_in = fopen(pRdmAppDet->app_dwnl_info, "r");
        FILE *fp_out = fopen(tmpfile, "w");
        if (fp_out) {
            char line[256];
            if (fp_in) {
                while (fgets(line, sizeof(line), fp_in)) {
                    if (strncmp(line, pRdmAppDet->app_name, strlen(pRdmAppDet->app_name)) != 0) {
                        fputs(line, fp_out);
                    }
                }
                fclose(fp_in);
            }
            // Append the new entry
            fprintf(fp_out, "%s %s %s/%s %d %s\n",
                pRdmAppDet->app_name,
                pRdmAppDet->pkg_name,
                pRdmAppDet->app_home,
                pRdmAppDet->app_name,
                pRdmAppDet->app_size_kb,
                rdm_status);
            fclose(fp_out);
            // Atomically replace the original file
            if (rename(tmpfile, pRdmAppDet->app_dwnl_info) != 0) {
                RDMError("Failed to rename temp file to %s\n", pRdmAppDet->app_dwnl_info);
            } else {
                RDMInfo("Meta data file updated successfully\n");
            }
        } else {
            RDMWarn("Unable to open temp meta data file: %s\n", tmpfile);
            if (fp_in) fclose(fp_in);
        }
    }
    else{
        RDMWarn("Package info path %s does not exist!\n", DLInfoPath);
    }
    if(DLInfoFile != NULL) {
        free(DLInfoFile);
        DLInfoPath = NULL;
        DLInfoFile = NULL;
    }
    return status;
}
