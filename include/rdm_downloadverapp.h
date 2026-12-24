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

#ifndef _RDM_DOWNLOADVERAPP_H_
#define _RDM_DOWNLOADVERAPP_H_

#define RDM_MAX_VER_LIST 10
#define MAX_APP_VERSIONS_ALLOWED 2

#define RDM_JSON_VER "*_package.json"

/* Bundle metadata paths */
#define BUNDLE_METADATA_CERT_PATH_BROADBAND "/nvram/etc/certs"
#define BUNDLE_METADATA_APPS_PATH_BROADBAND "/nvram/etc/apps"
#define BUNDLE_METADATA_CERT_PATH_DEFAULT "/media/apps/etc/certs"
#define BUNDLE_METADATA_APPS_PATH_DEFAULT "/media/apps/etc/apps"
#define BUNDLE_METADATA_CERT_PATH "/etc/certs"
#define BUNDLE_METADATA_APPS_PATH "/etc/apps"
/* Persistent locations of secure bundles; searched in this order */
#define BUNDLE_PERSISTENT_PATH_NVRAM "/nvram/cadl"
#define BUNDLE_PERSISTENT_PATH_OPT "/opt/cadl"
#define BUNDLE_PERSISTENT_PATH_VAR "/var/lib/cadl"

/* CPE Metadata Check Constants */
#define RDM_MAX_NAME_LEN 256
#define RDM_MAX_VERSION_LEN 64
#define RDM_PKG_DOWNLOAD_COMPLETE   0x00
#define RDM_PKG_DOWNLOAD_ERROR      0x01
#define RDM_PKG_EXTRACT_ERROR       0x02
#define RDM_PKG_INSTALL_COMPLETE    0x03
#define RDM_PKG_INSTALL_ERROR       0x04
#define RDM_PKG_VALIDATE_ERROR      0x05
#define RDM_PKG_POSTINSTALL_ERROR   0x06
#define RDM_PKG_INVALID_INPUT       0x07

/* CPE metadata check context */
typedef struct {
    CHAR cloud_bundle_name[RDM_MAX_NAME_LEN];
    CHAR cloud_bundle_ver[RDM_MAX_VERSION_LEN];
    CHAR cpe_bundle_ver[RDM_MAX_VERSION_LEN];
    CHAR app_cpe_metadata_file[RDM_APP_PATH_LEN];
    CHAR app_package_file[RDM_MAX_NAME_LEN];
    CHAR app_sign_file[RDM_MAX_NAME_LEN];
    CHAR app_dwld_dir[RDM_APP_PATH_LEN];
    CHAR app_home_dir[RDM_APP_PATH_LEN];
    INT32 versions_match;
    INT32 package_exists;
    INT32 signature_valid;
    INT32 secure_package;
    CHAR package_location[RDM_APP_PATH_LEN];
} RDM_CPE_CHECK_CONTEXT;

/** Compare the requested version with installed CPE metadata
 * Matching metadata does not establish package availability or signature validity.
 * Callers must continue through normal package extraction and validation.
 * @return RDM_SUCCESS if metadata versions match.
 * RDM_FAILURE if metadata is unavailable, invalid, or versions differ.
 */
INT32 rdmDwnlCPEMetadataCheck(const RDMAPPDetails *pRdmAppDet,
                               RDM_CPE_CHECK_CONTEXT *pCheckContext);

/* Finds an already available package tar. The download cache is searched
 * first; the persistent paths are searched only for secure packages.
 * Returns non-zero and fills pOutFile when found. */
INT32 rdmDwnlCPEFindPackage(const RDMAPPDetails *pRdmAppDet, CHAR *pOutFile);
#endif //_RDM_DOWNLOADVERAPP_H_
