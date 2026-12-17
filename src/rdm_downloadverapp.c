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

#include "rdm_types.h"
#include "rdm.h"
#include "rdm_utils.h"
#include "rdm_jsonquery.h"
#include "rdm_download.h"
#include "rdm_downloadutils.h"
#include "rdm_downloadverapp.h"
#include "rdm_openssl.h"
#include <unistd.h>
#ifndef GTEST_ENABLE
#include <system_utils.h>
#else
#include "unittest/mocks/system_utils.h"
#endif

/**
 * Determine metadata path and file based on bundle type
 * Returns: RDM_SUCCESS if metadata file found, RDM_FAILURE otherwise
 */
static INT32 rdmDwnlVAResolveMetadata(const RDMAPPDetails *pRdmAppDet,
                                      const CHAR *bundle_metadata_path,
                                      const CHAR *fallback_dir,
                                      const CHAR *bundle_desc,
                                      CHAR *app_cpe_metadata_file)
{
    
    if (pRdmAppDet == NULL) {
     RDMError("rdmDwnlVAResolveMetadata: pRdmAppDet is NULL\n");
     return RDM_FAILURE;
    }

    // Validate app_name length
    if (strlen(pRdmAppDet->app_name) >= RDM_APP_PATH_LEN) {
        RDMError("app_name too long for metadata path\n");
        return RDM_FAILURE;
    }

    CHAR temp_path[RDM_APP_PATH_LEN] = {0};

    RDMInfo("Checking Metadata for %s Bundles in %s\n", bundle_desc, bundle_metadata_path);
    
    /* Check if package metadata exists in primary location */
    
    snprintf(temp_path, sizeof(temp_path), "%s/%s_package.json",
             bundle_metadata_path, pRdmAppDet->app_name);
    
    if (access(temp_path, F_OK) == 0) {
        RDMInfo("Metadata for %s package found in %s\n",
                pRdmAppDet->app_name, bundle_metadata_path);
        strncpy(app_cpe_metadata_file, temp_path, RDM_APP_PATH_LEN - 1);
        return RDM_SUCCESS;
    }
    
    /* Check fallback location for bundles */
    
    snprintf(temp_path, sizeof(temp_path), "%s/%s_package.json",
             fallback_dir, pRdmAppDet->app_name);
    
    if (access(temp_path, F_OK) == 0) {
        RDMInfo("Metadata for %s package found in %s\n",
                pRdmAppDet->app_name, fallback_dir);
        strncpy(app_cpe_metadata_file, temp_path, RDM_APP_PATH_LEN - 1);
        return RDM_SUCCESS;
    }
    
    RDMInfo("Metadata for %s package not found\n", pRdmAppDet->app_name);
    return RDM_FAILURE;
}
static INT32 rdmDwnlVAGetMetadataPath(RDMAPPDetails *pRdmAppDet,
                                      CHAR *bundle_type,
                                      CHAR *app_cpe_metadata_file)
{
    CHAR bundle_metadata_path[RDM_APP_PATH_LEN] = {0};
    
    if (strcmp(bundle_type, "cert") == 0) {
        /* Set metadata path for cert bundles */
        snprintf(bundle_metadata_path, RDM_APP_PATH_LEN, "%s", BUNDLE_METADATA_CERT_PATH);
        return rdmDwnlVAResolveMetadata(pRdmAppDet,
                                        bundle_metadata_path,
                                        "/etc/certs",
                                        "Cert",
                                        app_cpe_metadata_file);
    } else if (strcmp(bundle_type, "app") == 0) {
        /* Set metadata path for app bundles */
        snprintf(bundle_metadata_path, RDM_APP_PATH_LEN, "%s", BUNDLE_METADATA_APPS_PATH);
        return rdmDwnlVAResolveMetadata(pRdmAppDet,
                                        bundle_metadata_path,
                                        "/etc/apps",
                                        "App",
                                        app_cpe_metadata_file);
    }
    
    RDMError("Unknown bundle type: %s\n", bundle_type);
    return RDM_FAILURE;
}
static INT32 rdmDwnlVAVerifyApp(RDMAPPDetails *pRdmAppDet, CHAR *pVer)
{
    if(rdmDwnlValidation(pRdmAppDet, pVer)) {
        RDMError("Failed to validate the app\n");
        return RDM_FAILURE;
    }

    return RDM_SUCCESS;
}

static VOID  rdmDwnlVAGetInstallVer(RDMAPPDetails *pRdmAppDet,
                                    CHAR **ppVer,  INT32 *pInum,
                                    CHAR **ppUver, INT32 *pUnum)
{
    INT32 num_ver = 0, f_ver = 0;
    INT32 status = RDM_SUCCESS;
    INT32 i = 0;
    CHAR *pkg_json[RDM_MAX_VER_LIST] = {0};
    CHAR app_cpe_metadata_file[RDM_APP_PATH_LEN] = {0};

    for(i = 0; i < RDM_MAX_VER_LIST; i++) {
        pkg_json[i] = calloc(RDM_APP_PATH_LEN, 1);
        if (pkg_json[i] == NULL) {
            RDMError("Unable to allocate package metadata path\n");
            *pInum = 0;
            goto cleanup;
        }
    }

    /* Check for metadata based on bundle type if bundle_type is set */
    if (pRdmAppDet->bundle_type[0] != '\0') {
        RDMInfo("Bundle type detected: %s. Checking metadata paths.\n", pRdmAppDet->bundle_type);
        status = rdmDwnlVAGetMetadataPath(pRdmAppDet, 
                                           pRdmAppDet->bundle_type,
                                           app_cpe_metadata_file);
        if (status == RDM_SUCCESS) {
            RDMInfo("Found metadata file: %s\n", app_cpe_metadata_file);
            /* Add metadata file to pkg_json list for version processing */
            INT32 length = snprintf(pkg_json[num_ver], RDM_APP_PATH_LEN, "%s",
                                    app_cpe_metadata_file);
            if (length < 0 || length >= RDM_APP_PATH_LEN) {
                RDMError("Package metadata path exceeds destination size\n");
                *pInum = 0;
                goto cleanup;
            }
            num_ver++;
        }
    }

    if (rdmFindPackageFiles(pRdmAppDet->app_home, RDM_JSON_VER, pkg_json,
                            RDM_APP_PATH_LEN, &num_ver, RDM_MAX_VER_LIST) != RDM_SUCCESS) {
        *pInum = 0;
        goto cleanup;
    }

    for(i = 0; i < num_ver; i++) {
        status = rdmJSONQuery(pkg_json[i], "version", ppVer[i]);
        if(status) {
            RDMWarn("Unable to get version\n");
        }

    }

    if(num_ver > 1) {
        qsString(ppVer, num_ver);
        num_ver = strRmDuplicate(ppVer, num_ver);
    }

    //Un-install the older versions
    if(num_ver > MAX_APP_VERSIONS_ALLOWED) {
        for(i = MAX_APP_VERSIONS_ALLOWED; i < num_ver; i++) {
            ppUver[*pUnum] = ppVer[i];
            (*pUnum)++;
            ppVer[i] = NULL;
        }
        num_ver = MAX_APP_VERSIONS_ALLOWED;
    }

    //Verify the installed apps
    f_ver = num_ver;
    for(i = 0; i < num_ver; i++) {
        status = rdmDwnlVAVerifyApp(pRdmAppDet, ppVer[i]);
        if(status) {
            ppUver[*pUnum] = ppVer[i];
            (*pUnum)++;
            ppVer[i] = "";
            f_ver--;
        }
    }
    if(num_ver > 1) {
        qsString(ppVer, num_ver);
    }

    *pInum = f_ver;

cleanup:
    for(i = 0; i < RDM_MAX_VER_LIST; i++) {
        free(pkg_json[i]);
    }
}

static INT32 rdmDwnlVAGetManifetVer(CHAR *pkgVersion, CHAR **ppVer)
{
    INT32 num_ver = 0;
    INT32 i =0;

    num_ver = strSplit(pkgVersion, " ", ppVer, RDM_MAX_VER_LIST);

    if(num_ver > 1) {
        qsString(ppVer, num_ver);
        num_ver = strRmDuplicate(ppVer, num_ver);

        if(num_ver > MAX_APP_VERSIONS_ALLOWED) {
            for(i = MAX_APP_VERSIONS_ALLOWED; i < num_ver; i++) {
                ppVer[i] = NULL;
            }
            num_ver = MAX_APP_VERSIONS_ALLOWED;
        }
    }

    for(i = 0; i < num_ver; i++) {
        CHAR *ptr = NULL;
        ptr = strstr(ppVer[i], "-v");
        if(ptr) {
            ppVer[i] = ptr+2;
        }
    }

    return num_ver;
}

static INT32 rdmDwnlVACheckList(CHAR **ppVer, CHAR *pVerify, INT32 num_ver)
{
    INT32 i = 0;

    for(i = 0; i < num_ver; i++) {
        if(!strcmp(ppVer[i], pVerify)) {
            return 1;
        }
    }
    return 0;
}

static VOID rdmDwnlVAGetFinalVer(CHAR **ppJver, INT32 jnum,
                                 CHAR **ppIver, INT32 inum,
                                 CHAR **ppFver, INT32 *pFnum,
                                 CHAR **ppUver, INT32 *pUnum)
{
    INT32 i = 0;
    INT32 fin_list = 0;
    INT32 t_num = 0;

    for(i = 0; i < jnum; i++) {
        ppFver[i] = ppJver[i];
    }
    for(i = 0; i < inum; i++) {
        ppFver[i + jnum] = ppIver[i];
    }
    fin_list = (jnum + inum);

    if(fin_list > 1) {
        qsString(ppFver, fin_list);
        fin_list = strRmDuplicate(ppFver, fin_list);
    }
    if(fin_list > MAX_APP_VERSIONS_ALLOWED) {
        for(i = MAX_APP_VERSIONS_ALLOWED; i < fin_list; i++) {
            ppFver[i] = "";
        }
        fin_list = MAX_APP_VERSIONS_ALLOWED;
    }

    /* Check for the older apps to be uninstalled on the system */
    t_num = *pUnum;
    for(i = 0; i < inum; i++) {
        if(!rdmDwnlVACheckList(ppFver, ppIver[i], fin_list)) {
            ppUver[t_num++] = ppIver[i];
        }
    }

    *pUnum = t_num;

    /* Check for apps versions to be installed on the system */
    t_num = fin_list;
    for(i = 0; i < t_num; i++) {
        if(rdmDwnlVACheckList(ppIver, ppFver[i], inum)) {
            ppFver[i] = "";
            fin_list--;
        }
    }
    if(t_num > 1) {
        qsString(ppFver, t_num);
    }

    *pFnum = fin_list;
}

static VOID rdmDwnlVAUnInstall(RDMAPPDetails *pRdmAppDet, CHAR **ppVer, INT32 num_ver)
{
    INT32 i = 0;
    CHAR vdapp[MAX_BUFF_SIZE];
    CHAR vhapp[MAX_BUFF_SIZE];

    for(i = 0; i < num_ver; i++) {
        RDMInfo("Uninstall the %s version of %s\n", pRdmAppDet->app_name, ppVer[i]);
        snprintf(vdapp, MAX_BUFF_SIZE, "%s/v%s", pRdmAppDet->app_dwnl_path, ppVer[i]);
        snprintf(vhapp, MAX_BUFF_SIZE, "%s/v%s", pRdmAppDet->app_home, ppVer[i]);
        rdmDwnlUnInstallApp(vdapp, vhapp);
    }
    removeFile(pRdmAppDet->app_dwnl_path);
    removeFile(pRdmAppDet->app_home);
}

static INT32 rdmDwnlVAInstall(RDMAPPDetails *pRdmAppDet, CHAR **ppVer, INT32 num_ver)
{
    INT32 i = 0;
    INT32 dlen = 0;
    INT32 hlen = 0;

    dlen = strlen(pRdmAppDet->app_dwnl_path);
    hlen = strlen(pRdmAppDet->app_home);

    for(i = 0; i < num_ver; i++) {
        RDMInfo("Install the %s version of %s\n", pRdmAppDet->app_name, ppVer[i]);
        pRdmAppDet->app_dwnl_path[dlen] = 0;
        pRdmAppDet->app_home[hlen] = 0;
        size_t app_dwnl_total_len = dlen + strlen("/v") + strlen(ppVer[i]) + 1; 
        if (app_dwnl_total_len <= RDM_APP_PATH_LEN) {
            strcat(pRdmAppDet->app_dwnl_path, "/v");
            strcat(pRdmAppDet->app_dwnl_path, ppVer[i]);
        } else {
            RDMError("Version path exceeds buffer, skipping.\n");
            continue;
        } 
	    size_t needed_hlen = hlen + strlen("/v") + strlen(ppVer[i]) + strlen("/package") + 1; 
        if (needed_hlen <= RDM_APP_PATH_LEN) {
            strcat(pRdmAppDet->app_home, "/v");
            strcat(pRdmAppDet->app_home, ppVer[i]);
            strcat(pRdmAppDet->app_home, "/package");
        } else {
            RDMError("App home path exceeds buffer length for %s/v%s/package\n", pRdmAppDet->app_name, ppVer[i]);
            pRdmAppDet->app_dwnl_path[dlen] = 0;
            continue;
        }
      

        if(rdmDownloadMgr(pRdmAppDet)) {
            RDMError("Failed to Install the App %s version of %s\n", pRdmAppDet->app_name, ppVer[i]);
        }
    }

    pRdmAppDet->app_dwnl_path[dlen] = 0;
    pRdmAppDet->app_home[hlen] = 0;

    return RDM_SUCCESS;
}

static VOID rdmDwnlVAGetDetails(RDMAPPDetails *pRdmAppDet,
                                CHAR **ppJver, INT32 *pJnum,
                                CHAR **ppIver, INT32 *pInum,
                                CHAR **ppFver, INT32 *pFnum,
                                CHAR **ppUver, INT32 *pUnum)
{
    INT32 jnum_ver = 0;
    INT32 inum_ver = 0;
    INT32 fnum_ver = 0;
    INT32 unum_ver = 0;

    /* Get the version details from the mainfest */
    jnum_ver = rdmDwnlVAGetManifetVer(pRdmAppDet->pkg_ver, ppJver);

    /* Get Already installed version details */
    rdmDwnlVAGetInstallVer(pRdmAppDet,
                           ppIver, &inum_ver,
                           ppUver, &unum_ver);

    /* Get version details to be installed and un-installed*/
    rdmDwnlVAGetFinalVer(ppJver, jnum_ver,
                         ppIver, inum_ver,
                         ppFver, &fnum_ver,
                         ppUver, &unum_ver);
    *pJnum = jnum_ver;
    *pInum = inum_ver;
    *pFnum = fnum_ver;
    *pUnum = unum_ver;
}

/* ============================================================================
 * CPE METADATA CHECK IMPLEMENTATION
 * Parity with rdmBundleMgr.sh CPE metadata check workflow
 * ============================================================================
 */

/**
 * Find CPE metadata file for given bundle
 * Checks dual paths: primary + fallback
 * Maps to shell script: metadata discovery logic
 */
static INT32 rdmDwnlCPEFindMetadata(const CHAR *app_name,
                                     const CHAR *primary_path,
                                     const CHAR *fallback_path,
                                     CHAR *metadata_file)
{
    CHAR temp_path[RDM_APP_PATH_LEN] = {0};
    int ret = 0;
    const CHAR *search_paths[2];
    int i = 0;

    if (app_name == NULL || metadata_file == NULL) {
        RDMError("rdmDwnlCPEFindMetadata: Invalid parameters\n");
        return RDM_FAILURE;
    }

    // Validate app_name length
    if (strlen(app_name) >= RDM_APP_PATH_LEN) {
        RDMError("app_name too long for metadata path\n");
        return RDM_FAILURE;
    }

    /* Set up search path list */
    search_paths[0] = primary_path;
    search_paths[1] = fallback_path;

    /* Try each path in sequence */
    for (i = 0; i < 2; i++) {
        if (search_paths[i] == NULL) {
            continue;
        }

        ret = snprintf(temp_path, sizeof(temp_path), "%s/%s_package.json",
			search_paths[i], app_name);
    /* Try fallback path */
    ret = snprintf(temp_path, sizeof(temp_path), "%s/%s_package.json",
                   fallback_path, app_name);
    
    if (ret < 0 || ret >= (int)sizeof(temp_path)) {
        RDMError("Metadata path truncated for path: %s\n", search_paths[i]);
        return RDM_FAILURE;
    }

    if (access(temp_path, F_OK) == 0) {
        RDMInfo("CPE Metadata found in fallback path: %s\n", temp_path);
        strncpy(metadata_file, temp_path, RDM_APP_PATH_LEN - 1);
        metadata_file[RDM_APP_PATH_LEN - 1] = '\0';
        return RDM_SUCCESS;
    }

    RDMDebug("Metadata not found in path: %s\n", search_paths[i]);
  }
    RDMInfo("CPE Metadata not found for %s in any location\n", app_name);
    return RDM_FAILURE;
}

/**
 * Extract installed version from CPE metadata JSON
 * Maps to shell script: getPkgMetadata $APP_CPE_METADATA_FILE $PKG_METADATA_VER
 */
static INT32 rdmDwnlCPEGetInstalledVersion(const CHAR *metadata_file,
                                           CHAR *installed_ver)
{
    if (metadata_file == NULL || installed_ver == NULL) {
        RDMError("rdmDwnlCPEGetInstalledVersion: Invalid parameters\n");
        return RDM_FAILURE;
    }

    if (access(metadata_file, F_OK) != 0) {
        RDMError("Metadata file not accessible: %s\n", metadata_file);
        return RDM_FAILURE;
    }

    /* Use existing JSON query to extract version */
    CHAR version_buffer[RDM_MAX_VERSION_LEN] = {0};
    INT32 status = rdmJSONQuery(metadata_file, "$.version", version_buffer);

    if (status != RDM_SUCCESS || strlen(version_buffer) == 0) {
       RDMWarn("Could not extract version from metadata: %s\n", metadata_file);
       return RDM_FAILURE;
    }

    strncpy(installed_ver, version_buffer, RDM_MAX_VERSION_LEN - 1);
    installed_ver[RDM_MAX_VERSION_LEN - 1] = '\0';

    RDMInfo("Extracted installed version from CPE metadata: %s\n", installed_ver);
    return RDM_SUCCESS;
}

static INT32 rdmDwnlCPEGetSecurePackage(const CHAR *metadata_file)
{
    CHAR *secure_value = NULL;

    if (metadata_file == NULL) {
        RDMInfo("Metadata file path is NULL, defaulting secure_package to 'no'\n");
        return 0;  /* Default: not secure */
    }

    if (access(metadata_file, F_OK) != 0) {
        RDMError("Metadata file not accessible: %s\n", metadata_file);
        return 0;  /* Default: not secure */
    }

    /* Use JSON query to extract secure_package field */
    secure_value = rdmJsonQuery(metadata_file, "$.secure_package");

    if (secure_value == NULL) {
        RDMInfo("secure_package field not found in metadata, defaulting to 'no'\n");
        return 0;
    }

    if (strlen(secure_value) == 0) {
        RDMInfo("secure_package field is empty, treating as 'no'\n");
        free(secure_value);
        return 0;
    }

    /* Check for exact string match "yes" (case-sensitive) */
    if (strcmp(secure_value, "yes") == 0) {
        RDMInfo("Secure package detected: secure_package='yes' (mandatory validation required)\n");
        free(secure_value);
        return 1;  /* Secure package requires validation */
    }

    /* Any other value (including "no") defaults to non-secure */
    RDMInfo("Secure package setting: '%s' (treating as non-secure)\n", secure_value);
    free(secure_value);
    return 0;  /* Not secure */
}

/**
 * Compare cloud version with installed CPE version
 * Maps to shell script: [ "x$cloud_bundle_ver" != "x$cpe_bundle_ver" ]
 */
static INT32 rdmDwnlCPECompareVersions(const CHAR *cloud_version,
                                       const CHAR *cpe_version)
{
    if (cloud_version == NULL || cpe_version == NULL) {
        RDMError("rdmDwnlCPECompareVersions: Invalid parameters\n");
        return RDM_FAILURE;
    }

    if (strlen(cpe_version) == 0) {
        RDMWarn("Installed version is empty, download needed\n");
        return RDM_FAILURE;
    }

    if (strcmp(cloud_version, cpe_version) == 0) {
        RDMInfo("Versions match - Cloud: %s, Installed: %s (Skip Download)\n",
                cloud_version, cpe_version);
        return RDM_SUCCESS;
    }

    RDMInfo("Versions differ - Cloud: %s, Installed: %s (Download Needed)\n",
            cloud_version, cpe_version);
    return RDM_FAILURE;
}

/**
 * Search for existing app package in known directories
 * Maps to shell script: searchApp() function
 */
static INT32 rdmDwnlCPESearchApp(const CHAR *app_name,
                                  CHAR *dwld_dir,
                                  CHAR *home_dir)
{
    CHAR temp_dwld[RDM_APP_PATH_LEN] = {0};
    CHAR temp_home[RDM_APP_PATH_LEN] = {0};
    int ret = 0;

    if (app_name == NULL || dwld_dir == NULL || home_dir == NULL) {
        RDMError("rdmDwnlCPESearchApp: Invalid parameters\n");
        return RDM_FAILURE;
    }

    // Validate input length to prevent buffer overflow
    // Longest format: "/media/apps/rdm/downloads/APPNAME" (27 + 255 = 282 bytes needed)
    if (strlen(app_name) >= RDM_APP_PATH_LEN) {
        RDMError("app_name too long\n");
        return RDM_FAILURE;
    }

    // Check if any path construction would exceed buffer
    // "/tmp/rdm/downloads/" = 20 chars + app_name + null = 21 + strlen(app_name)
    if (strlen(app_name) + 21 >= RDM_APP_PATH_LEN) {
        RDMError("app_name too long for search path construction\n");
        return RDM_FAILURE;
    }

    /* Search Path 1: /tmp locations */
    ret = snprintf(temp_dwld, sizeof(temp_dwld), "/tmp/rdm/downloads/%s", app_name);
    if (ret < 0 || ret >= (int)sizeof(temp_dwld)) {
        RDMError("Download path truncated for /tmp\n");
        return RDM_FAILURE;
    }
    
    ret = snprintf(temp_home, sizeof(temp_home), "/tmp/%s", app_name);
    if (ret < 0 || ret >= (int)sizeof(temp_home)) {
        RDMError("Home path truncated for /tmp\n");
        return RDM_FAILURE;
    }

    if (access(temp_dwld, F_OK) == 0 && access(temp_home, F_OK) == 0) {
        RDMInfo("Found package at /tmp paths - dwld: %s, home: %s\n",
                temp_dwld, temp_home);
        strncpy(dwld_dir, temp_dwld, RDM_APP_PATH_LEN - 1);
        strncpy(home_dir, temp_home, RDM_APP_PATH_LEN - 1);
        return RDM_SUCCESS;
    }

    /* Search Path 2: /media locations */
    ret = snprintf(temp_dwld, sizeof(temp_dwld), "/media/apps/rdm/downloads/%s", app_name);
    if (ret < 0 || ret >= (int)sizeof(temp_dwld)) {
        RDMError("Download path truncated for /media\n");
        return RDM_FAILURE;
    }
    
    ret = snprintf(temp_home, sizeof(temp_home), "/media/apps/%s", app_name);
    if (ret < 0 || ret >= (int)sizeof(temp_home)) {
        RDMError("Home path truncated for /media\n");
        return RDM_FAILURE;
    }

    if (access(temp_dwld, F_OK) == 0 && access(temp_home, F_OK) == 0) {
        RDMInfo("Found package at /media paths - dwld: %s, home: %s\n",
                temp_dwld, temp_home);
        strncpy(dwld_dir, temp_dwld, RDM_APP_PATH_LEN - 1);
        strncpy(home_dir, temp_home, RDM_APP_PATH_LEN - 1);
        return RDM_SUCCESS;
    }

    RDMInfo("Package not found for %s in any search path\n", app_name);
    return RDM_FAILURE;
}

/**
 * Verify bundle files exist and are valid
 * Maps to shell script: sanityCheckBundle() function
 */
static INT32 rdmDwnlCPESanityCheckBundle(const CHAR *bundle_name,
                                         const CHAR *bundle_version,
                                         const CHAR *dwld_dir)
{
    CHAR tar_file[RDM_APP_PATH_LEN] = {0};
    CHAR sig_file[RDM_APP_PATH_LEN] = {0};
    int ret = 0;

    if (bundle_name == NULL || bundle_version == NULL || dwld_dir == NULL) {
        RDMError("rdmDwnlCPESanityCheckBundle: Invalid parameters\n");
        return RDM_FAILURE;
    }

    // Validate input lengths to prevent buffer overflow
    // Format: dwld_dir + "/" + bundle_name + "_" + bundle_version + ".tar"
    if (strlen(bundle_name) >= RDM_APP_PATH_LEN) {
        RDMError("bundle_name path too long\n");
        return RDM_FAILURE;
    }
    if (strlen(bundle_version) >= RDM_APP_PATH_LEN) {
        RDMError("bundle_version path too long\n");
        return RDM_FAILURE;
    }
    if (strlen(dwld_dir) >= RDM_APP_PATH_LEN) {
        RDMError("dwld_dir path too long\n");
        return RDM_FAILURE;
    }
    
    // Calculate actual space needed: dwld_dir + "/" + bundle_name + "_" + bundle_version + ".tar"
    // Need: strlen(dwld_dir) + 1 + strlen(bundle_name) + 1 + strlen(bundle_version) + 4 + 1
    size_t needed = strlen(dwld_dir) + strlen(bundle_name) + strlen(bundle_version) + 7;
    if (needed >= RDM_APP_PATH_LEN) {
        RDMError("Combined path too long for buffer (need %zu, have %d)\n", 
                 needed, RDM_APP_PATH_LEN);
        return RDM_FAILURE;
    }

    /* Construct expected filenames */
    ret = snprintf(tar_file, sizeof(tar_file), "%s/%s_%s.tar",
                   dwld_dir, bundle_name, bundle_version);
    if (ret < 0 || ret >= (int)sizeof(tar_file)) {
        RDMError("TAR file path truncated\n");
        return RDM_FAILURE;
    }

    ret = snprintf(sig_file, sizeof(sig_file), "%s/%s_%s.sig",
                   dwld_dir, bundle_name, bundle_version);
    if (ret < 0 || ret >= (int)sizeof(sig_file)) {
        RDMError("SIG file path truncated\n");
        return RDM_FAILURE;
    }
    RDMDebug("Sanity check - TAR: %s, SIG: %s\n", tar_file, sig_file);

    /* Verify TAR file exists and has content */
    if (access(tar_file, F_OK) != 0) {
        RDMError("Bundle TAR file missing: %s\n", tar_file);
        return RDM_FAILURE;
    }

    if (access(tar_file, R_OK) != 0) {
        RDMError("Bundle TAR file not readable: %s\n", tar_file);
        return RDM_FAILURE;
    }

    /* Verify SIG file exists and has content */
    if (access(sig_file, F_OK) != 0) {
        RDMError("Bundle SIG file missing: %s\n", sig_file);
        return RDM_FAILURE;
    }

    if (access(sig_file, R_OK) != 0) {
        RDMError("Bundle SIG file not readable: %s\n", sig_file);
        return RDM_FAILURE;
    }

    RDMInfo("Sanity check PASSED for bundle %s v%s\n",
            bundle_name, bundle_version);
    return RDM_SUCCESS;
}

/**
 * Verify bundle signature using openssl verifier
 * Maps to shell script: verifyAppSignature() function
 */
static INT32 rdmDwnlCPEVerifySignature(const CHAR *dwld_dir,
                                       const CHAR *app_package_file,
                                       const CHAR *app_sign_file,
                                       const CHAR *app_home_dir)
{
    CHAR full_package_path[RDM_APP_PATH_LEN] = {0};
    CHAR full_sign_path[RDM_APP_PATH_LEN] = {0};
    UINT8 *kms_pub_key = NULL;
    size_t kms_pub_key_len = 0;
    CHAR reply_msg[REPLY_MSG_LEN] = {0};
    INT32 reply_msg_len = REPLY_MSG_LEN;
    INT32 result = RDM_FAILURE;
    int ret = 0;

    if (dwld_dir == NULL || app_package_file == NULL ||
        app_sign_file == NULL || app_home_dir == NULL) {
        RDMError("rdmDwnlCPEVerifySignature: Invalid parameters\n");
        return RDM_FAILURE;
    }

    // Validate input lengths to prevent buffer overflow
    if (strlen(dwld_dir) >= RDM_APP_PATH_LEN) {
        RDMError("dwld_dir path too long\n");
        return RDM_FAILURE;
    }
    if (strlen(app_package_file) >= RDM_APP_PATH_LEN) {
        RDMError("app_package_file path too long\n");
        return RDM_FAILURE;
    }
    if (strlen(app_sign_file) >= RDM_APP_PATH_LEN) {
        RDMError("app_sign_file path too long\n");
        return RDM_FAILURE;
    }

    RDMDebug("Verifying signature - Tarball: %s, Signature: %s\n",
             app_package_file, app_sign_file);

    // Build full paths
    ret = snprintf(full_package_path, sizeof(full_package_path), 
                   "%s/%s", dwld_dir, app_package_file);

    if (ret < 0 || ret >= (int)sizeof(full_package_path)) {
        RDMError("Package path truncated\n");
        return RDM_FAILURE;
    }
    
    ret = snprintf(full_sign_path, sizeof(full_sign_path), 
                   "%s/%s", dwld_dir, app_sign_file);
    if (ret < 0 || ret >= (int)sizeof(full_sign_path)) {
        RDMError("Sign path truncated\n");
        return RDM_FAILURE;
    }

    // Verify files are readable
    if (access(full_package_path, R_OK) != 0) {
        RDMError("Package file not readable: %s\n", full_package_path);
        return RDM_FAILURE;
    }

    if (access(full_sign_path, R_OK) != 0) {
        RDMError("Signature file not readable: %s\n", full_sign_path);
        return RDM_FAILURE;
    }

    // Retrieve KMS public key
    if (rdmDecryptKey(&kms_pub_key, &kms_pub_key_len) != 0) {
        RDMError("Unable to retrieve KMS public key\n");
        return RDM_FAILURE;
    }

    // Initialize SSL library
    rdmInitSslLib();

    // Verify signature using openssl function
    result = rdmOpensslRsafileSignatureVerify(full_package_path, -1,
                                             full_sign_path,
                                             kms_pub_key, kms_pub_key_len,
                                             reply_msg, &reply_msg_len);

    // Cleanup public key
    rdmFreeKmsPubKey(&kms_pub_key, kms_pub_key_len);

    if (result == RDM_SUCCESS) {
        RDMInfo("Signature verification PASSED\n");
        return RDM_SUCCESS;
    }

    RDMError("Signature verification FAILED: %s\n", reply_msg);
    return RDM_FAILURE;
}

/**
 * Update package installation status
 * Maps to shell script: updatePkgStatus() function
 */
static INT32 rdmDwnlCPEUpdateStatus(INT32 status_code)
{
    switch (status_code) {
        case RDM_PKG_INSTALL_COMPLETE:
            RDMInfo("Status: Package installation/validation complete\n");
            break;
        case RDM_PKG_INSTALL_ERROR:
            RDMError("Status: Package installation/validation failed\n");
            break;
        case RDM_PKG_DOWNLOAD_COMPLETE:
            RDMInfo("Status: Package download completed\n");
            break;
        case RDM_PKG_INVALID_INPUT:
            RDMError("Status: Invalid bundle input\n");
            break;
        default:
            RDMWarn("Status: Unknown status code %d\n", status_code);
            break;
    }

    /* Call management layer status update */
    return RDM_SUCCESS;
}

/**
 * Main CPE Metadata Check - Parity with rdmBundleMgr.sh
 * Complete implementation of CPE metadata checking workflow
 */
INT32 rdmDwnlCPEMetadataCheck(const RDMAPPDetails *pRdmAppDet,
                              RDM_CPE_CHECK_CONTEXT *pCheckContext)
{
    INT32 status = RDM_FAILURE;
    CHAR primary_path[RDM_APP_PATH_LEN] = {0};
    CHAR fallback_path[RDM_APP_PATH_LEN] = {0};
    CHAR temp_package_file[RDM_APP_PATH_LEN] = {0};
    CHAR temp_sign_file[RDM_APP_PATH_LEN] = {0};
    int ret = 0;

    RDMInfo("=== CPE Metadata Check START ===\n");

    if (pRdmAppDet == NULL || pCheckContext == NULL) {
        RDMError("CPE Metadata Check: Invalid input parameters\n");
        return RDM_FAILURE;
    }

    /* Initialize context */
    memset(pCheckContext, 0, sizeof(RDM_CPE_CHECK_CONTEXT));
    strncpy(pCheckContext->cloud_bundle_name, pRdmAppDet->app_name,
            RDM_MAX_NAME_LEN - 1);
    strncpy(pCheckContext->cloud_bundle_ver, pRdmAppDet->pkg_ver,
            RDM_MAX_VERSION_LEN - 1);

    /* Construct filenames for verification */
    // Validate input lengths: app_name + "_" + pkg_ver + ".tar" should fit in 128
    if (strlen(pRdmAppDet->app_name) + strlen(pRdmAppDet->pkg_ver) + 6 >= 128) {
        RDMError("app_name or pkg_ver too long for filename construction\n");
        return RDM_FAILURE;
    }
    ret = snprintf(temp_package_file, sizeof(temp_package_file),
                   "%s_%s.tar", pRdmAppDet->app_name, pRdmAppDet->pkg_ver);
    if (ret < 0 || ret >= (int)sizeof(temp_package_file)) {
        RDMError("Package filename truncated\n");
        return RDM_FAILURE;
    }

    ret = snprintf(temp_sign_file, sizeof(temp_sign_file),
                   "%s_%s.sig", pRdmAppDet->app_name, pRdmAppDet->pkg_ver);
    if (ret < 0 || ret >= (int)sizeof(temp_sign_file)) {
        RDMError("Sign filename truncated\n");
        return RDM_FAILURE;
    }
    
    strncpy(pCheckContext->app_package_file, temp_package_file, RDM_MAX_NAME_LEN - 1);
    pCheckContext->app_package_file[RDM_MAX_NAME_LEN - 1] = '\0';
    strncpy(pCheckContext->app_sign_file, temp_sign_file, RDM_MAX_NAME_LEN - 1);
    pCheckContext->app_sign_file[RDM_MAX_NAME_LEN - 1] = '\0';

    RDMInfo("CPE Check: Bundle %s v%s\n",
            pCheckContext->cloud_bundle_name, pCheckContext->cloud_bundle_ver);

    /* Step 1: Determine metadata paths based on bundle type and device */
    /* Device-dependent logic from rdmBundleMgr.sh */

    if (strcmp(pRdmAppDet->bundle_type, "cert") == 0) {
	    /* Use device-specific paths for certificates */
        snprintf(primary_path, sizeof(primary_path), "%s", BUNDLE_METADATA_CERT_PATH_BROADBAND);
        snprintf(fallback_path, sizeof(fallback_path), "%s", BUNDLE_METADATA_CERT_PATH_DEFAULT);
    } else if (strcmp(pRdmAppDet->bundle_type, "app") == 0) {
        /* Use device-specific paths for applications */
        snprintf(primary_path, sizeof(primary_path), "%s", BUNDLE_METADATA_APPS_PATH_BROADBAND);
        snprintf(fallback_path, sizeof(fallback_path), "%s", BUNDLE_METADATA_APPS_PATH_DEFAULT);
    } else {
        RDMWarn("Unknown bundle type: %s, using default paths\n",
                pRdmAppDet->bundle_type);
	snprintf(primary_path, sizeof(primary_path), "%s", BUNDLE_METADATA_APPS_PATH_DEFAULT);
        snprintf(fallback_path, sizeof(fallback_path), "%s", BUNDLE_METADATA_APPS_PATH_BROADBAND);
    }

    /* Step 2: Find metadata file (multi-path search) */
    status = rdmDwnlCPEFindMetadata(pCheckContext->cloud_bundle_name,
                                     primary_path, fallback_path,
                                     pCheckContext->app_cpe_metadata_file);

    /* If not found in device paths, try /etc paths as final fallback */
    if (status != RDM_SUCCESS) {
        CHAR etc_path[RDM_APP_PATH_LEN] = {0};

        if (strcmp(pRdmAppDet->bundle_type, "cert") == 0) {
            snprintf(etc_path, sizeof(etc_path), "%s", BUNDLE_METADATA_CERT_PATH);
        } else {
            snprintf(etc_path, sizeof(etc_path), "%s", BUNDLE_METADATA_APPS_PATH);
        }

        status = rdmDwnlCPEFindMetadata(pCheckContext->cloud_bundle_name,
                                       etc_path, NULL,
                                       pCheckContext->app_cpe_metadata_file);
    }

    if (status != RDM_SUCCESS &&
        pRdmAppDet->bundle_type[0] == '\0') {
        RDMInfo("Bundle type unspecified - checking certificate metadata\n");

        status = rdmDwnlCPEFindMetadata(
            pCheckContext->cloud_bundle_name,
            BUNDLE_METADATA_CERT_PATH_BROADBAND,
            BUNDLE_METADATA_CERT_PATH_DEFAULT,
            pCheckContext->app_cpe_metadata_file);

        if (status != RDM_SUCCESS) {
            status = rdmDwnlCPEFindMetadata(
                pCheckContext->cloud_bundle_name,
                BUNDLE_METADATA_CERT_PATH,
                NULL,
                pCheckContext->app_cpe_metadata_file);
        }
    }

    if (status != RDM_SUCCESS) {
        RDMInfo("Metadata not found - proceed with download\n");
        rdmDwnlCPEUpdateStatus(RDM_PKG_DOWNLOAD_COMPLETE);
        RDMInfo("=== CPE Metadata Check: METADATA_NOT_FOUND (download) ===\n");
        return RDM_FAILURE;
    }

    /* Step 3: Extract installed version from metadata */
    status = rdmDwnlCPEGetInstalledVersion(pCheckContext->app_cpe_metadata_file,
                                           pCheckContext->cpe_bundle_ver);

    if (status != RDM_SUCCESS) {
        RDMInfo("Could not extract installed version - proceed with download\n");
        rdmDwnlCPEUpdateStatus(RDM_PKG_DOWNLOAD_COMPLETE);
        RDMInfo("=== CPE Metadata Check: VERSION_EXTRACT_FAILED (download) ===\n");
        return RDM_FAILURE;
    }

    pCheckContext->secure_package = rdmDwnlCPEGetSecurePackage(pCheckContext->app_cpe_metadata_file);
    RDMInfo("Metadata check: secure_package=%d\n", pCheckContext->secure_package);

    /* Step 4: Compare versions */
    status = rdmDwnlCPECompareVersions(pCheckContext->cloud_bundle_ver,
                                       pCheckContext->cpe_bundle_ver);

    if (status != RDM_SUCCESS) {
        RDMInfo("Versions do not match - proceed with download\n");
        rdmDwnlCPEUpdateStatus(RDM_PKG_DOWNLOAD_COMPLETE);
        RDMInfo("=== CPE Metadata Check: VERSION_MISMATCH (download) ===\n");
        return RDM_FAILURE;
    }

    /* Versions MATCH - Optimize: Verify existing package */
    pCheckContext->versions_match = TRUE;
    RDMInfo("Versions match! Proceeding with package validation...\n");

    /* Step 5: Search for existing package */
    status = rdmDwnlCPESearchApp(pCheckContext->cloud_bundle_name,
                                 pCheckContext->app_dwld_dir,
                                 pCheckContext->app_home_dir);

    if (status != RDM_SUCCESS) {
        RDMWarn("Package files not found - proceed with download\n");
        rdmDwnlCPEUpdateStatus(RDM_PKG_DOWNLOAD_COMPLETE);
        RDMInfo("=== CPE Metadata Check: PACKAGE_NOT_FOUND (download) ===\n");
        return RDM_FAILURE;
    }

    pCheckContext->package_exists = TRUE;
    RDMInfo("Found existing package at: %s\n", pCheckContext->app_dwld_dir);

    /* Step 6: Sanity check bundle files */
    status = rdmDwnlCPESanityCheckBundle(pCheckContext->cloud_bundle_name,
                                        pCheckContext->cloud_bundle_ver,
                                        pCheckContext->app_dwld_dir);

    if (status != RDM_SUCCESS) {
        RDMWarn("Sanity check failed - proceed with download\n");
        rdmDwnlCPEUpdateStatus(RDM_PKG_DOWNLOAD_COMPLETE);
        RDMInfo("=== CPE Metadata Check: SANITY_CHECK_FAILED (download) ===\n");
        return RDM_FAILURE;
    }

    /* Step 7: Verify signature */
    status = rdmDwnlCPEVerifySignature(pCheckContext->app_dwld_dir,
                                      pCheckContext->app_package_file,
                                      pCheckContext->app_sign_file,
                                      pCheckContext->app_home_dir);

    if (status != RDM_SUCCESS) {
        RDMError("Signature verification failed - cleanup and download\n");
        /* Cleanup invalid package */
        removeFile(pCheckContext->app_dwld_dir);
        removeFile(pCheckContext->app_home_dir);
        rdmDwnlCPEUpdateStatus(RDM_PKG_DOWNLOAD_COMPLETE);
        RDMInfo("=== CPE Metadata Check: SIGNATURE_INVALID (download) ===\n");
        return RDM_FAILURE;
    }

    /* SUCCESS: Package is valid and correct version */
    pCheckContext->signature_valid = TRUE;
    rdmDwnlCPEUpdateStatus(RDM_PKG_INSTALL_COMPLETE);

    RDMInfo("✓ CPE Metadata Check PASSED\n");
    RDMInfo("✓ Package %s v%s is already installed and valid\n",
            pCheckContext->cloud_bundle_name, pCheckContext->cloud_bundle_ver);
    RDMInfo("✓ OPTIMIZATION: SKIP DOWNLOAD\n");
    RDMInfo("=== CPE Metadata Check: SUCCESS (skip download) ===\n");

    return RDM_SUCCESS;
}

INT32 rdmDownloadVerApp(RDMAPPDetails *pRdmAppDet)
{
    INT32 status = RDM_SUCCESS;
    CHAR *jver_list[RDM_MAX_VER_LIST] = {0};
    CHAR *iver_list[RDM_MAX_VER_LIST] = {0};
    CHAR *fver_list[RDM_MAX_VER_LIST] = {0};
    CHAR *uver_list[RDM_MAX_VER_LIST] = {0};
    INT32 jnum_ver = 0;
    INT32 inum_ver = 0;
    INT32 fnum_ver = 0;
    INT32 unum_ver = 0;
    RDM_CPE_CHECK_CONTEXT check_context = {0};
 
    RDMInfo("Version App download\n");


    /* CPE Metadata Check: Optimization to skip download if version already installed */
    status = rdmDwnlCPEMetadataCheck(pRdmAppDet, &check_context);
    if (status == RDM_SUCCESS) {
        RDMInfo("OPTIMIZATION: Requested version already installed - skipping download\n");
        return RDM_SUCCESS;
    }

    rdmDwnlVAGetDetails(pRdmAppDet,
                        jver_list, &jnum_ver,
                        iver_list, &inum_ver,
                        fver_list, &fnum_ver,
                        uver_list, &unum_ver);

    /* Uninstall the apps */
    if(unum_ver > 0) {
        rdmDwnlVAUnInstall(pRdmAppDet, uver_list, unum_ver);
    }

    /* Install the apps */
    if(fnum_ver > 0) {
        status = rdmDwnlVAInstall(pRdmAppDet, fver_list, fnum_ver);
    }

    return status;
}
