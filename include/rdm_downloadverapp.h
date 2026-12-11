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
#define BUNDLE_METADATA_CERT_PATH "/opt/certs/metadata"
#define BUNDLE_METADATA_APPS_PATH "/opt/apps/metadata"
#define BUNDLE_METADATA_CERT_PATH_BROADBAND "/nvram/etc/certs"
#define BUNDLE_METADATA_APPS_PATH_BROADBAND "/nvram/etc/apps"
#define BUNDLE_METADATA_CERT_PATH_DEFAULT "/media/apps/etc/certs"
#define BUNDLE_METADATA_APPS_PATH_DEFAULT "/media/apps/etc/apps"
#define BUNDLE_METADATA_CERT_PATH "/etc/certs"
#define BUNDLE_METADATA_APPS_PATH "/etc/apps"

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
} RDM_CPE_CHECK_CONTEXT;

/**
 * CPE Metadata Check - Main Orchestration Function
 * Parity with rdmBundleMgr.sh CPE metadata check workflow
 *
 * Decision tree:
 * 1. Find metadata file (dual-path search)
 * 2. Extract installed version from metadata
 * 3. Compare with cloud version
 * 4. IF MATCH:
 *    a. Search for existing package files
 *    b. Sanity check bundle files
 *    c. Verify signature
 *    d. Report success
 *    e. RETURN: RDM_SUCCESS (optimization: skip download)
 * 5. ELSE:
 *    - RETURN: RDM_FAILURE (proceed with download)
 *
 * @param pRdmAppDet       - App details (name, version, bundle_type)
 * @param pCheckContext    - OUT: Check result details
 * @return RDM_SUCCESS if versions match and package is valid (skip download)
 *         RDM_FAILURE if versions differ or package invalid (proceed download)
 */
INT32 rdmDwnlCPEMetadataCheck(const RDMAPPDetails *pRdmAppDet,
                              RDM_CPE_CHECK_CONTEXT *pCheckContext);
#endif //_RDM_DOWNLOADVERAPP_H_
