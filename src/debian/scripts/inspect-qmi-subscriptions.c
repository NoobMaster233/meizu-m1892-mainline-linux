/* SPDX-License-Identifier: MIT
 * One-shot QMI utility, not a polling daemon. The explicit
 * --prepare-receive-only-secondary mode supplies RF-off startup policy;
 * other modes remain bounded diagnostics.
 * NAS Bind Subscription changes this fresh client's binding only.
 * Wire definition: NAS 0x0045, TLV 0x01, one byte: primary=0, secondary=1.
 * Cross-checked against Qualcomm NAS IDL and Fibocom's published client.
 * Optional --secondary-cs-only restricts secondary NAS to CS/GSM/UMTS with
 * POWER_CYCLE duration, while RF is off. No persistent NV/profile writes.
 * No RF enable, data-session start or SMS send methods.
 */
#include <gio/gio.h>
#include <libqmi-glib.h>
#include <libqrtr-glib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <glib/gstdio.h>

static GMainLoop *loop;
static GAsyncResult *pending;
static gboolean live_read_only;
static gboolean prepare_secondary_sms;
static gboolean sms_status;
static gboolean watch_secondary_sms;
static guint watch_seconds = 120;
static gboolean watch_primary_client;
static gint64 private_sms_index = -1;
static const gchar *private_sms_path;
static QmiMessage *control_request(QmiDevice *, QmiClient *, guint16, guint8,
                                   const guint8 *, gsize, gboolean, GError **);

static gboolean stop_watch(gpointer data)
{
    g_main_loop_quit(data);
    return G_SOURCE_REMOVE;
}

static void sms_event(QmiClientWms *client, QmiIndicationWmsEventReportOutput *output, gpointer data)
{
    QmiWmsStorageType storage;
    guint32 index;
    (void)client; (void)data;
    if (qmi_indication_wms_event_report_output_get_mt_message(output, &storage, &index, NULL))
        printf("wms_subscription=1 incoming_event=yes storage=%s index=%u\n",
               qmi_wms_storage_type_get_string(storage), index);
    else
        printf("wms_subscription=1 incoming_event=yes stored_index=absent\n");
    /* Do not dump PDUs, addresses or SMS content into diagnostic logs. */
    fflush(stdout);
}

static void done(GObject *object, GAsyncResult *result, gpointer data)
{
    (void)object; (void)data;
    pending = g_object_ref(result);
    g_main_loop_quit(loop);
}

static GAsyncResult *wait_result(void)
{
    g_main_loop_run(loop);
    return g_steal_pointer(&pending);
}

static gboolean check_host(gboolean startup_policy)
{
    g_autofree gchar *model = NULL;
    g_autofree gchar *output = NULL;
    gint status = 1;
    if (!g_file_get_contents("/sys/firmware/devicetree/base/model", &model, NULL, NULL) ||
        strcmp(model, "Meizu 16th Plus (M1892)"))
        return FALSE;
    /* Persisted NM preference may be ON; startup policy independently requires
     * actual DMS low-power and runs before ModemManager's RF handoff. */
    if (startup_policy) {
        g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, NULL);
        g_autoptr(GVariant) reply = NULL;
        gboolean owned = TRUE;
        if (!bus) return FALSE;
        reply = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
            "org.freedesktop.DBus", "NameHasOwner", g_variant_new("(s)", "org.freedesktop.ModemManager1"),
            G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 5000, NULL, NULL);
        if (!reply) return FALSE;
        g_variant_get(reply, "(b)", &owned);
        if (owned) g_printerr("receive_only_secondary: stop ModemManager before preparing subscriptions\n");
        return !owned;
    }
    if (!g_spawn_command_line_sync("nmcli radio wwan", &output, NULL, &status, NULL) ||
        status != 0 || (!live_read_only && strcmp(g_strstrip(output), "disabled")))
        return FALSE;
    return TRUE;
}

static gboolean low_power(QmiDevice *device)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GAsyncResult) result = NULL;
    QmiClient *client;
    QmiMessageDmsGetOperatingModeOutput *output;
    QmiDmsOperatingMode mode;
    gboolean ok = FALSE;
    qmi_device_allocate_client(device, QMI_SERVICE_DMS, QMI_CID_NONE, 5, NULL, done, NULL);
    result = wait_result();
    client = qmi_device_allocate_client_finish(device, result, &error);
    g_clear_object(&result);
    if (!client) goto out;
    qmi_client_dms_get_operating_mode(QMI_CLIENT_DMS(client), NULL, 5, NULL, done, NULL);
    result = wait_result();
    output = qmi_client_dms_get_operating_mode_finish(QMI_CLIENT_DMS(client), result, &error);
    g_clear_object(&result);
    if (output) {
        ok = qmi_message_dms_get_operating_mode_output_get_result(output, &error) &&
             qmi_message_dms_get_operating_mode_output_get_mode(output, &mode, &error) &&
             mode == QMI_DMS_OPERATING_MODE_LOW_POWER;
        qmi_message_dms_get_operating_mode_output_unref(output);
    }
    qmi_device_release_client(device, client, QMI_DEVICE_RELEASE_CLIENT_FLAGS_RELEASE_CID, 5, NULL, done, NULL);
    g_clear_object(&result);
    result = wait_result();
    qmi_device_release_client_finish(device, result, NULL);
    g_object_unref(client);
out:
    if (error) g_printerr("DMS check: %s\n", error->message);
    return ok;
}

static gboolean inspect_subscription(QrtrNode *node, guint8 subscription, gboolean restrict_secondary)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GAsyncResult) result = NULL;
    g_autoptr(QmiDevice) device = NULL;
    g_autoptr(QmiClient) client = NULL;
    QmiMessage *request = NULL, *response = NULL;
    const guint8 *tlv;
    guint16 length = 0;
    gboolean ok = FALSE;

    qmi_device_new_from_node(node, NULL, done, NULL);
    result = wait_result();
    device = qmi_device_new_from_node_finish(result, &error);
    g_clear_object(&result);
    if (!device) goto out;
    qmi_device_open(device, QMI_DEVICE_OPEN_FLAGS_AUTO, 5, NULL, done, NULL);
    result = wait_result();
    if (!qmi_device_open_finish(device, result, &error)) goto out;
    g_clear_object(&result);
    if (!live_read_only && !low_power(device)) goto out;

    qmi_device_allocate_client(device, QMI_SERVICE_NAS, QMI_CID_NONE, 5, NULL, done, NULL);
    result = wait_result();
    client = qmi_device_allocate_client_finish(device, result, &error);
    g_clear_object(&result);
    if (!client) goto out;
    request = qmi_message_new(QMI_SERVICE_NAS, qmi_client_get_cid(client), 100, 0x0045);
    if (!qmi_message_add_raw_tlv(request, 0x01, &subscription, 1, &error)) goto out;
    qmi_device_command_full(device, request, NULL, 5, NULL, done, NULL);
    result = wait_result();
    response = qmi_device_command_full_finish(device, result, &error);
    g_clear_object(&result);
    if (!response) goto out;
    tlv = qmi_message_get_raw_tlv(response, 0x02, &length);
    if (!tlv || length != 4) goto out;
    printf("subscription=%u bind_result=%u bind_error=%u\n", subscription,
           tlv[0] | (tlv[1] << 8), tlv[2] | (tlv[3] << 8));
    if (tlv[0] || tlv[1] || tlv[2] || tlv[3]) goto out;

    if (restrict_secondary && subscription == 1) {
        QmiMessageNasSetSystemSelectionPreferenceInput *input;
        QmiMessageNasSetSystemSelectionPreferenceOutput *output;
        if (!low_power(device)) goto out;
        input = qmi_message_nas_set_system_selection_preference_input_new();
        qmi_message_nas_set_system_selection_preference_input_set_service_domain_preference(
            input, QMI_NAS_SERVICE_DOMAIN_PREFERENCE_CS_ONLY, NULL);
        qmi_message_nas_set_system_selection_preference_input_set_mode_preference(
            input, QMI_NAS_RAT_MODE_PREFERENCE_GSM | QMI_NAS_RAT_MODE_PREFERENCE_UMTS, NULL);
        qmi_message_nas_set_system_selection_preference_input_set_change_duration(
            input, QMI_NAS_CHANGE_DURATION_POWER_CYCLE, NULL);
        qmi_client_nas_set_system_selection_preference(QMI_CLIENT_NAS(client), input, 5, NULL, done, NULL);
        result = wait_result();
        output = qmi_client_nas_set_system_selection_preference_finish(QMI_CLIENT_NAS(client), result, &error);
        g_clear_object(&result);
        qmi_message_nas_set_system_selection_preference_input_unref(input);
        if (!output) goto out;
        ok = qmi_message_nas_set_system_selection_preference_output_get_result(output, &error);
        qmi_message_nas_set_system_selection_preference_output_unref(output);
        if (!ok) goto out;
        ok = FALSE;
        printf("subscription=1 cs_only_request=accepted duration=power-cycle\n");
    }

    qmi_client_nas_get_system_selection_preference(QMI_CLIENT_NAS(client), NULL, 5, NULL, done, NULL);
    result = wait_result();
    {
        QmiMessageNasGetSystemSelectionPreferenceOutput *pref;
        QmiNasServiceDomainPreference domain;
        QmiNasVoiceDomainPreference voice;
        QmiNasUsagePreference usage;
        QmiNasRatModePreference mode;
        pref = qmi_client_nas_get_system_selection_preference_finish(QMI_CLIENT_NAS(client), result, &error);
        g_clear_object(&result);
        if (!pref) goto out;
        if (!qmi_message_nas_get_system_selection_preference_output_get_result(pref, &error)) {
            qmi_message_nas_get_system_selection_preference_output_unref(pref);
            goto out;
        }
        if (qmi_message_nas_get_system_selection_preference_output_get_service_domain_preference(pref, &domain, NULL))
            printf("subscription=%u service_domain=%s\n", subscription, qmi_nas_service_domain_preference_get_string(domain));
        if (qmi_message_nas_get_system_selection_preference_output_get_voice_domain_preference(pref, &voice, NULL))
            printf("subscription=%u voice_preference=%s\n", subscription, qmi_nas_voice_domain_preference_get_string(voice));
        if (qmi_message_nas_get_system_selection_preference_output_get_usage_preference(pref, &usage, NULL))
            printf("subscription=%u usage_preference=%s\n", subscription, qmi_nas_usage_preference_get_string(usage));
        if (qmi_message_nas_get_system_selection_preference_output_get_mode_preference(pref, &mode, NULL))
            printf("subscription=%u rat_mask=%u\n", subscription, mode);
        qmi_message_nas_get_system_selection_preference_output_unref(pref);
    }
    qmi_client_nas_get_home_network(QMI_CLIENT_NAS(client), NULL, 5, NULL, done, NULL);
    result = wait_result();
    {
        QmiMessageNasGetHomeNetworkOutput *home;
        guint16 mcc = 0, mnc = 0;
        const gchar *name = NULL;
        home = qmi_client_nas_get_home_network_finish(QMI_CLIENT_NAS(client), result, &error);
        g_clear_object(&result);
        if (home) {
            if (qmi_message_nas_get_home_network_output_get_result(home, NULL) &&
                qmi_message_nas_get_home_network_output_get_home_network(home, &mcc, &mnc, &name, NULL)) {
                printf("subscription=%u home_mcc=%u\n", subscription, mcc);
                printf("subscription=%u home_mnc=%u\n", subscription, mnc);
            } else
                printf("subscription=%u home_mcc=unavailable\n", subscription);
            qmi_message_nas_get_home_network_output_unref(home);
        }
    }
    qmi_client_nas_get_serving_system(QMI_CLIENT_NAS(client), NULL, 5, NULL, done, NULL);
    result = wait_result();
    {
        QmiMessageNasGetServingSystemOutput *serving;
        QmiNasRegistrationState registration;
        QmiNasAttachState cs, ps;
        QmiNasNetworkType network;
        GArray *radios = NULL;
        serving = qmi_client_nas_get_serving_system_finish(QMI_CLIENT_NAS(client), result, &error);
        g_clear_object(&result);
        if (serving) {
            if (qmi_message_nas_get_serving_system_output_get_result(serving, NULL) &&
                qmi_message_nas_get_serving_system_output_get_serving_system(serving, &registration, &cs, &ps, &network, &radios, NULL)) {
                printf("subscription=%u registration=%s cs=%s ps=%s\n", subscription,
                       qmi_nas_registration_state_get_string(registration),
                       qmi_nas_attach_state_get_string(cs), qmi_nas_attach_state_get_string(ps));
                for (guint i = 0; radios && i < radios->len; i++)
                    printf("subscription=%u radio=%s\n", subscription,
                        qmi_nas_radio_interface_get_string(g_array_index(radios, QmiNasRadioInterface, i)));
            }
            qmi_message_nas_get_serving_system_output_unref(serving);
        }
    }
    qmi_client_nas_get_system_info(QMI_CLIENT_NAS(client), NULL, 5, NULL, done, NULL);
    result = wait_result();
    {
        QmiMessageNasGetSystemInfoOutput *info;
        QmiNasLteVoiceDomain voice;
        gboolean supported;
        info = qmi_client_nas_get_system_info_finish(QMI_CLIENT_NAS(client), result, &error);
        g_clear_object(&result);
        if (info) {
            if (qmi_message_nas_get_system_info_output_get_result(info, NULL)) {
                gboolean reject_valid = FALSE, forbidden_valid = FALSE, forbidden = FALSE;
                gboolean roaming_valid = FALSE;
                QmiNasNetworkServiceDomain reject_domain;
                QmiNasRejectCause reject_cause;
                QmiNasRoamingStatus roaming;
                if (qmi_message_nas_get_system_info_output_get_lte_system_info_v2(info,
                    NULL, NULL, NULL, NULL, &roaming_valid, &roaming,
                    &forbidden_valid, &forbidden, NULL, NULL, NULL, NULL,
                    &reject_valid, &reject_domain, &reject_cause,
                    NULL, NULL, NULL, NULL, NULL, NULL)) {
                    if (roaming_valid)
                        printf("subscription=%u lte_roaming_status=%u\n", subscription, (guint)roaming);
                    if (forbidden_valid)
                        printf("subscription=%u lte_forbidden=%u\n", subscription, forbidden);
                    printf("subscription=%u lte_reject_info_valid=%u\n", subscription, reject_valid);
                    if (reject_valid)
                        printf("subscription=%u lte_reject_domain=%u lte_reject_cause=%u\n",
                               subscription, (guint)reject_domain, (guint)reject_cause);
                }
                if (qmi_message_nas_get_system_info_output_get_lte_voice_domain(info, &voice, NULL))
                    printf("subscription=%u lte_voice_domain=%s\n", subscription, qmi_nas_lte_voice_domain_get_string(voice));
                if (qmi_message_nas_get_system_info_output_get_lte_voice_support(info, &supported, NULL))
                    printf("subscription=%u lte_voice_supported=%u\n", subscription, supported);
                if (qmi_message_nas_get_system_info_output_get_ims_voice_support(info, &supported, NULL))
                    printf("subscription=%u ims_voice_supported=%u\n", subscription, supported);
            }
            qmi_message_nas_get_system_info_output_unref(info);
        }
    }
    if (live_read_only) {
        QmiMessageNasGetSignalInfoOutput *signal;
        gint8 rssi, rsrq;
        gint16 rsrp, snr;
        qmi_client_nas_get_signal_info(QMI_CLIENT_NAS(client), NULL, 5, NULL, done, NULL);
        result = wait_result();
        signal = qmi_client_nas_get_signal_info_finish(QMI_CLIENT_NAS(client), result, NULL);
        g_clear_object(&result);
        if (signal) {
            if (qmi_message_nas_get_signal_info_output_get_result(signal, NULL) &&
                qmi_message_nas_get_signal_info_output_get_lte_signal_strength(signal, &rssi, &rsrq, &rsrp, &snr, NULL))
                printf("subscription=%u lte_rssi_dbm=%d lte_rsrp_dbm=%d lte_rsrq_db=%d lte_snr_tenth_db=%d\n",
                       subscription, rssi, rsrp, rsrq, snr);
            qmi_message_nas_get_signal_info_output_unref(signal);
        }
    }
    /* SMS domain is a documented NAS SYS_INFO TLV not exposed by libqmi 1.36.
     * 0=no SMS, 1=IMS, 2=1x, 3=3GPP. It describes capability, not delivery. */
    {
        g_autoptr(GError) sms_error = NULL;
        QmiMessage *sms_info = control_request(device, client, 0x4d, 0, NULL, 0, FALSE, &sms_error);
        if (sms_info) {
            const guint8 *value = qmi_message_get_raw_tlv(sms_info, 0x38, &length);
            if (value && length == 4) {
                guint32 domain;
                memcpy(&domain, value, 4);
                printf("subscription=%u lte_sms_domain=%u\n", subscription, GUINT32_FROM_LE(domain));
            } else printf("subscription=%u lte_sms_domain=absent\n", subscription);
            qmi_message_unref(sms_info);
        }
    }
    ok = live_read_only || low_power(device);
out:
    if (error) g_printerr("subscription=%u error=%s\n", subscription, error->message);
    if (response) qmi_message_unref(response);
    if (request) qmi_message_unref(request);
    if (client) {
        qmi_device_release_client(device, client, QMI_DEVICE_RELEASE_CLIENT_FLAGS_RELEASE_CID, 5, NULL, done, NULL);
        g_clear_object(&result);
        result = wait_result();
        qmi_device_release_client_finish(device, result, NULL);
        g_clear_object(&result);
    }
    if (device && qmi_device_is_open(device)) {
        qmi_device_close_async(device, 5, NULL, done, NULL);
        g_clear_object(&result);
        result = wait_result();
        qmi_device_close_finish(device, result, NULL);
    }
    return ok;
}

/* DSD uses one-based 32-bit subscription IDs, unlike NAS's zero-based byte.
 * Published IDL: Bind=0x27, GetBinding=0x28, NotifyData=0x34, GetData=0x35.
 * Only the explicit OFF values are supported by the write path below.
 */
static QmiMessage *control_request(QmiDevice *device, QmiClient *client,
                              guint16 id, guint8 tlv_type, const guint8 *payload,
                              gsize payload_length, gboolean block_data, GError **error)
{
    static guint16 transaction = 200;
    g_autoptr(GAsyncResult) result = NULL;
    QmiMessage *request, *response;
    const guint8 *status;
    guint16 length = 0;
    guint8 disabled = 0;
    if (block_data && (qmi_client_get_service(client) != QMI_SERVICE_DSD || id != 0x34)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Data OFF is only valid for DSD Notify Data Settings");
        return NULL;
    }
    request = qmi_message_new(qmi_client_get_service(client), qmi_client_get_cid(client), transaction++, id);
    if (payload && !qmi_message_add_raw_tlv(request, tlv_type, payload, payload_length, error)) {
        qmi_message_unref(request);
        return NULL;
    }
    if (block_data &&
        (!qmi_message_add_raw_tlv(request, 0x10, &disabled, 1, error) ||
         !qmi_message_add_raw_tlv(request, 0x11, &disabled, 1, error))) {
        qmi_message_unref(request);
        return NULL;
    }
    qmi_device_command_full(device, request, NULL, 5, NULL, done, NULL);
    result = wait_result();
    response = qmi_device_command_full_finish(device, result, error);
    qmi_message_unref(request);
    if (!response) return NULL;
    status = qmi_message_get_raw_tlv(response, 0x02, &length);
    if (!status || length != 4 || status[0] || status[1] || status[2] || status[3]) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                    "QMI message 0x%04x rejected, protocol error=%u", id,
                    status && length == 4 ? status[2] | (status[3] << 8) : 65535);
        qmi_message_unref(response);
        return NULL;
    }
    return response;
}

static gboolean inspect_data_settings(QrtrNode *node, guint8 subscription, gboolean block_data)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GAsyncResult) result = NULL;
    g_autoptr(QmiDevice) device = NULL;
    g_autoptr(QmiClient) client = NULL;
    QmiMessage *response = NULL;
    guint8 binding[4] = {subscription, 0, 0, 0};
    guint16 length = 0;
    const guint8 *value;
    gboolean ok = FALSE;
    qmi_device_new_from_node(node, NULL, done, NULL);
    result = wait_result();
    device = qmi_device_new_from_node_finish(result, &error);
    g_clear_object(&result);
    if (!device) goto out;
    qmi_device_open(device, QMI_DEVICE_OPEN_FLAGS_AUTO, 5, NULL, done, NULL);
    result = wait_result();
    if (!qmi_device_open_finish(device, result, &error)) goto out;
    g_clear_object(&result);
    if (!live_read_only && !low_power(device)) goto out;
    qmi_device_allocate_client(device, QMI_SERVICE_DSD, QMI_CID_NONE, 5, NULL, done, NULL);
    result = wait_result();
    client = qmi_device_allocate_client_finish(device, result, &error);
    g_clear_object(&result);
    if (!client) goto out;
    response = control_request(device, client, 0x27, 0x01, binding, sizeof(binding), FALSE, &error);
    if (!response) goto out;
    qmi_message_unref(response);
    response = control_request(device, client, 0x28, 0, NULL, 0, FALSE, &error);
    if (!response) goto out;
    value = qmi_message_get_raw_tlv(response, 0x10, &length);
    if (!value || length != 4 || memcmp(value, binding, sizeof(binding))) {
        g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "DSD binding readback mismatch");
        goto out;
    }
    printf("dsd_subscription=%u binding_readback=PASS\n", subscription);
    qmi_message_unref(response);
    response = NULL;
    if (block_data) {
        if (subscription != 2 || !low_power(device)) goto out;
        response = control_request(device, client, 0x34, 0, NULL, 0, TRUE, &error);
        if (!response) goto out;
        printf("dsd_subscription=2 disable_data_and_roaming_request=accepted\n");
        qmi_message_unref(response);
        response = NULL;
    }
    response = control_request(device, client, 0x35, 0, NULL, 0, FALSE, &error);
    if (!response) goto out;
    for (guint8 type = 0x10; type <= 0x11; type++) {
        value = qmi_message_get_raw_tlv(response, type, &length);
        if (!value || length != 1) {
            g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "DSD data settings field absent");
            goto out;
        }
        printf("dsd_subscription=%u %s=%u\n", subscription,
               type == 0x10 ? "data_service_enabled" : "data_roaming_enabled", value[0]);
        if (block_data && value[0]) {
            g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "DSD disable readback mismatch");
            goto out;
        }
    }
    ok = live_read_only || low_power(device);
out:
    if (error) g_printerr("dsd_subscription=%u error=%s\n", subscription, error->message);
    if (response) qmi_message_unref(response);
    if (client) {
        qmi_device_release_client(device, client, QMI_DEVICE_RELEASE_CLIENT_FLAGS_RELEASE_CID, 5, NULL, done, NULL);
        g_clear_object(&result);
        result = wait_result();
        qmi_device_release_client_finish(device, result, NULL);
        g_clear_object(&result);
    }
    if (device && qmi_device_is_open(device)) {
        qmi_device_close_async(device, 5, NULL, done, NULL);
        g_clear_object(&result);
        result = wait_result();
        qmi_device_close_finish(device, result, NULL);
    }
    return ok;
}

static gboolean inspect_sms_storage(QrtrNode *node, guint8 subscription)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GAsyncResult) result = NULL;
    g_autoptr(QmiDevice) device = NULL;
    g_autoptr(QmiClient) client = NULL;
    QmiMessage *request = NULL, *response = NULL;
    const guint8 *status;
    guint16 length = 0;
    gboolean ok = FALSE;
    qmi_device_new_from_node(node, NULL, done, NULL);
    result = wait_result();
    device = qmi_device_new_from_node_finish(result, &error);
    g_clear_object(&result);
    if (!device) goto out;
    qmi_device_open(device, QMI_DEVICE_OPEN_FLAGS_AUTO, 5, NULL, done, NULL);
    result = wait_result();
    if (!qmi_device_open_finish(device, result, &error)) goto out;
    g_clear_object(&result);
    if (!live_read_only && !low_power(device)) goto out;
    qmi_device_allocate_client(device, QMI_SERVICE_WMS, QMI_CID_NONE, 5, NULL, done, NULL);
    result = wait_result();
    client = qmi_device_allocate_client_finish(device, result, &error);
    g_clear_object(&result);
    if (!client) goto out;
    /* Published WMS Bind Subscription: 0x004c, TLV 1, one byte, zero-based. */
    request = qmi_message_new(QMI_SERVICE_WMS, qmi_client_get_cid(client), 300, 0x004c);
    if (!qmi_message_add_raw_tlv(request, 1, &subscription, 1, &error)) goto out;
    qmi_device_command_full(device, request, NULL, 5, NULL, done, NULL);
    result = wait_result();
    response = qmi_device_command_full_finish(device, result, &error);
    g_clear_object(&result);
    if (!response) goto out;
    status = qmi_message_get_raw_tlv(response, 2, &length);
    if (!status || length != 4) goto out;
    printf("wms_subscription=%u bind_result=%u bind_error=%u\n", subscription,
           status[0] | (status[1] << 8), status[2] | (status[3] << 8));
    if (status[0] || status[1] || status[2] || status[3]) goto out;
    qmi_message_unref(response);
    response = control_request(device, client, 0x58, 0, NULL, 0, FALSE, &error);
    if (!response) goto out;
    status = qmi_message_get_raw_tlv(response, 0x10, &length);
    if (!status || length != 1 || status[0] != subscription) {
        g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "WMS binding readback mismatch");
        goto out;
    }
    printf("wms_subscription=%u binding_readback=PASS\n", subscription);
    if (private_sms_index >= 0) {
        g_autoptr(QmiMessageWmsRawReadInput) input = qmi_message_wms_raw_read_input_new();
        g_autoptr(QmiMessageWmsRawReadOutput) output = NULL;
        g_autofree gchar *directory = g_path_get_dirname(private_sms_path);
        struct stat st;
        QmiWmsMessageTagType message_tag;
        QmiWmsMessageFormat format;
        GArray *data = NULL;
        gint fd;
        gsize written = 0;
        if (subscription != 1 || g_stat(directory, &st) || !S_ISDIR(st.st_mode) ||
            st.st_uid != geteuid() || (st.st_mode & 0077)) {
            g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED, "SMS capture requires an existing owner-only directory");
            goto out;
        }
        qmi_message_wms_raw_read_input_set_message_memory_storage_id(input, QMI_WMS_STORAGE_TYPE_NV, (guint32)private_sms_index, NULL);
        qmi_message_wms_raw_read_input_set_message_mode(input, QMI_WMS_MESSAGE_MODE_GSM_WCDMA, NULL);
        qmi_client_wms_raw_read(QMI_CLIENT_WMS(client), input, 5, NULL, done, NULL);
        result = wait_result();
        output = qmi_client_wms_raw_read_finish(QMI_CLIENT_WMS(client), result, &error);
        g_clear_object(&result);
        if (!output || !qmi_message_wms_raw_read_output_get_result(output, &error) ||
            !qmi_message_wms_raw_read_output_get_raw_message_data(output, &message_tag, &format, &data, &error)) goto out;
        if (!data || !data->len || data->len > 4096) goto out;
        fd = g_open(private_sms_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (fd < 0) {
            g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "private SMS capture output unavailable; no overwrite");
            goto out;
        }
        while (written < data->len) {
            ssize_t n = write(fd, data->data + written, data->len - written);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            written += n;
        }
        close(fd);
        if (written != data->len) { g_unlink(private_sms_path); goto out; }
        printf("private_secondary_sms=index:%u format:%s bytes:%u tag:%u\n",
            (guint32)private_sms_index, qmi_wms_message_format_get_string(format), data->len, message_tag);
        /* No payload/address/content on stdout; no delete or modify-tag call. */
        ok = TRUE;
        goto out;
    }
    if (sms_status) {
        const struct { guint16 id; guint8 type; guint8 size; const char *name; } queries[] = {
            {0x48, 0x10, 1, "ims_transport_registered"},
            {0x4a, 0x10, 1, "ims_transport_network_status"},
            {0x5c, 0x11, 4, "sms_service_ready_status"},
            {0x51, 0x10, 1, "lte_domain_preference"},
            {0x51, 0x11, 1, "gw_domain_preference"},
        };
        for (guint i = 0; i < G_N_ELEMENTS(queries); i++) {
            g_autoptr(GError) query_error = NULL;
            QmiMessage *reply = control_request(device, client, queries[i].id, 0, NULL, 0, FALSE, &query_error);
            if (reply) {
                const guint8 *value = qmi_message_get_raw_tlv(reply, queries[i].type, &length);
                if (value && length == queries[i].size) {
                    guint32 decoded = value[0];
                    if (length == 4) memcpy(&decoded, value, 4);
                    printf("wms_subscription=%u %s=%u\n", subscription, queries[i].name, GUINT32_FROM_LE(decoded));
                } else printf("wms_subscription=%u %s=absent\n", subscription, queries[i].name);
                qmi_message_unref(reply);
            } else printf("wms_subscription=%u %s=unavailable\n", subscription, queries[i].name);
        }
        QmiMessageWmsGetRoutesOutput *routes_output;
        GArray *routes = NULL;
        qmi_client_wms_get_routes(QMI_CLIENT_WMS(client), NULL, 5, NULL, done, NULL);
        result = wait_result();
        routes_output = qmi_client_wms_get_routes_finish(QMI_CLIENT_WMS(client), result, &error);
        g_clear_object(&result);
        if (!routes_output) goto out;
        ok = qmi_message_wms_get_routes_output_get_result(routes_output, &error) &&
             qmi_message_wms_get_routes_output_get_route_list(routes_output, &routes, &error);
        if (ok) for (guint i = 0; routes && i < routes->len; i++) {
            QmiMessageWmsGetRoutesOutputRouteListElement route =
                g_array_index(routes, QmiMessageWmsGetRoutesOutputRouteListElement, i);
            printf("wms_subscription=%u route_type=%u class=%u storage=%u action=%u\n",
                   subscription, route.message_type, route.message_class, route.storage, route.receipt_action);
        }
        qmi_message_wms_get_routes_output_unref(routes_output);
        if (!ok) goto out;
    }
    if (prepare_secondary_sms) {
        QmiMessageWmsSetRoutesInput *input;
        QmiMessageWmsSetRoutesOutput *output;
        QmiMessageWmsSetRoutesInputRouteListElement route;
        GArray *routes;
        if (subscription != 1 || !low_power(device)) goto out;
        input = qmi_message_wms_set_routes_input_new();
        routes = g_array_sized_new(FALSE, FALSE, sizeof(route), 2);
        memset(&route, 0, sizeof(route));
        route.message_type = QMI_WMS_MESSAGE_TYPE_POINT_TO_POINT;
        route.message_class = QMI_WMS_MESSAGE_CLASS_0;
        route.storage = QMI_WMS_STORAGE_TYPE_NV;
        route.receipt_action = QMI_WMS_RECEIPT_ACTION_STORE_AND_NOTIFY;
        g_array_append_val(routes, route);
        route.message_class = QMI_WMS_MESSAGE_CLASS_1;
        g_array_append_val(routes, route);
        /* Plain test SMS has no message class. The modem default for NONE is
         * TRANSFER_ONLY, which is lost without a live secondary WMS client.
         * Store these on the modem, leaving SIM-data-download class 2 alone. */
        route.message_class = QMI_WMS_MESSAGE_CLASS_NONE;
        g_array_append_val(routes, route);
        qmi_message_wms_set_routes_input_set_route_list(input, routes, NULL);
        qmi_client_wms_set_routes(QMI_CLIENT_WMS(client), input, 5, NULL, done, NULL);
        result = wait_result();
        output = qmi_client_wms_set_routes_finish(QMI_CLIENT_WMS(client), result, &error);
        g_clear_object(&result);
        qmi_message_wms_set_routes_input_unref(input);
        g_array_unref(routes);
        if (!output) goto out;
        ok = qmi_message_wms_set_routes_output_get_result(output, &error);
        qmi_message_wms_set_routes_output_unref(output);
        if (!ok) goto out;
        printf("wms_subscription=1 incoming_storage=nv route=store-and-notify\n");
    }
    for (guint storage = 0; storage < 2; storage++) {
      for (guint tag = 0; tag < 2; tag++) {
        QmiMessageWmsListMessagesInput *input = qmi_message_wms_list_messages_input_new();
        QmiMessageWmsListMessagesOutput *output;
        g_autoptr(GError) storage_error = NULL;
        GArray *messages = NULL;
        QmiWmsStorageType kind = storage ? QMI_WMS_STORAGE_TYPE_NV : QMI_WMS_STORAGE_TYPE_UIM;
        qmi_message_wms_list_messages_input_set_storage_type(input, kind, NULL);
        qmi_message_wms_list_messages_input_set_message_mode(input, QMI_WMS_MESSAGE_MODE_GSM_WCDMA, NULL);
        /* This modem rejects LIST_ALL with MissingArgument. Use the same
         * explicit tag path as ModemManager's existing per-tag fallback. */
        qmi_message_wms_list_messages_input_set_message_tag(input,
            tag ? QMI_WMS_MESSAGE_TAG_TYPE_MT_READ : QMI_WMS_MESSAGE_TAG_TYPE_MT_NOT_READ, NULL);
        qmi_client_wms_list_messages(QMI_CLIENT_WMS(client), input, 5, NULL, done, NULL);
        result = wait_result();
        output = qmi_client_wms_list_messages_finish(QMI_CLIENT_WMS(client), result, &error);
        g_clear_object(&result);
        qmi_message_wms_list_messages_input_unref(input);
        if (output && qmi_message_wms_list_messages_output_get_result(output, &storage_error) &&
            qmi_message_wms_list_messages_output_get_message_list(output, &messages, NULL)) {
            printf("wms_subscription=%u storage=%s %s_count=%u\n", subscription,
                   storage ? "nv" : "uim", tag ? "read" : "unread", messages ? messages->len : 0);
            ok = TRUE;
        } else {
            printf("wms_subscription=%u storage=%s %s_count=unavailable error=%s\n", subscription,
                   storage ? "nv" : "uim", tag ? "read" : "unread", storage_error ? storage_error->message : "list-field-absent-or-transport-error");
        }
        if (output) qmi_message_wms_list_messages_output_unref(output);
        g_clear_error(&error);
      }
    }
    if (watch_secondary_sms && subscription == 1) {
        QmiMessageWmsSetEventReportInput *input = qmi_message_wms_set_event_report_input_new();
        QmiMessageWmsSetEventReportOutput *output;
        if (watch_primary_client) {
            const guint8 enabled = 1;
            QmiMessage *reply = control_request(device, client, 0x45, 1, &enabled, 1, FALSE, &error);
            if (!reply) goto out;
            qmi_message_unref(reply);
            reply = control_request(device, client, 0x57, 0, NULL, 0, FALSE, &error);
            if (!reply) goto out;
            status = qmi_message_get_raw_tlv(reply, 0x10, &length);
            ok = status && length == 1 && status[0] == 1;
            qmi_message_unref(reply);
            if (!ok) goto out;
            printf("wms_subscription=1 diagnostic_primary_client_readback=PASS\n");
        }
        qmi_message_wms_set_event_report_input_set_new_mt_message_indicator(input, TRUE, NULL);
        gulong handler = g_signal_connect(client, "event-report", G_CALLBACK(sms_event), NULL);
        qmi_client_wms_set_event_report(QMI_CLIENT_WMS(client), input, 5, NULL, done, NULL);
        result = wait_result();
        output = qmi_client_wms_set_event_report_finish(QMI_CLIENT_WMS(client), result, &error);
        g_clear_object(&result);
        qmi_message_wms_set_event_report_input_unref(input);
        ok = output && qmi_message_wms_set_event_report_output_get_result(output, &error);
        if (output) qmi_message_wms_set_event_report_output_unref(output);
        if (ok) {
            printf("SECONDARY_RECEIVE_WATCH_READY duration_seconds=%u\n", watch_seconds);
            fflush(stdout);
            g_timeout_add_seconds(watch_seconds, stop_watch, loop);
            g_main_loop_run(loop);
            printf("SECONDARY_RECEIVE_WATCH_FINISHED\n");
        }
        g_signal_handler_disconnect(client, handler);
        if (watch_primary_client) {
            const guint8 disabled = 0;
            QmiMessage *reply = control_request(device, client, 0x45, 1, &disabled, 1, FALSE, &error);
            if (!reply) ok = FALSE;
            else qmi_message_unref(reply);
        }
    }
out:
    if (error) g_printerr("wms_subscription=%u error=%s\n", subscription, error->message);
    if (response) qmi_message_unref(response);
    if (request) qmi_message_unref(request);
    if (client) {
        qmi_device_release_client(device, client, QMI_DEVICE_RELEASE_CLIENT_FLAGS_RELEASE_CID, 5, NULL, done, NULL);
        g_clear_object(&result);
        result = wait_result();
        qmi_device_release_client_finish(device, result, NULL);
        g_clear_object(&result);
    }
    if (device && qmi_device_is_open(device)) {
        qmi_device_close_async(device, 5, NULL, done, NULL);
        g_clear_object(&result);
        result = wait_result();
        qmi_device_close_finish(device, result, NULL);
    }
    return ok;
}

static gboolean inspect_own_number(QrtrNode *node, guint8 subscription)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GAsyncResult) result = NULL;
    g_autoptr(QmiDevice) device = NULL;
    g_autoptr(QmiClient) client = NULL;
    QmiMessage *response = NULL;
    QmiMessageDmsGetMsisdnOutput *number_output = NULL;
    const guint8 *value;
    const gchar *number = NULL;
    guint8 binding[4] = {subscription, 0, 0, 0};
    guint16 length = 0;
    gboolean ok = FALSE;
    qmi_device_new_from_node(node, NULL, done, NULL);
    result = wait_result();
    device = qmi_device_new_from_node_finish(result, &error);
    g_clear_object(&result);
    if (!device) goto out;
    qmi_device_open(device, QMI_DEVICE_OPEN_FLAGS_AUTO, 5, NULL, done, NULL);
    result = wait_result();
    if (!qmi_device_open_finish(device, result, &error)) goto out;
    g_clear_object(&result);
    if (!live_read_only && !low_power(device)) goto out;
    qmi_device_allocate_client(device, QMI_SERVICE_DMS, QMI_CID_NONE, 5, NULL, done, NULL);
    result = wait_result();
    client = qmi_device_allocate_client_finish(device, result, &error);
    g_clear_object(&result);
    if (!client) goto out;
    /* DMS Bind/GetBinding use 32-bit IDs primary=1, secondary=2. */
    response = control_request(device, client, 0x54, 0x01, binding, sizeof(binding), FALSE, &error);
    if (!response) goto out;
    qmi_message_unref(response);
    response = control_request(device, client, 0x55, 0, NULL, 0, FALSE, &error);
    if (!response) goto out;
    value = qmi_message_get_raw_tlv(response, 0x10, &length);
    if (!value || length != 4 || memcmp(value, binding, sizeof(binding))) {
        g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "DMS binding readback mismatch");
        goto out;
    }
    printf("dms_subscription=%u binding_readback=PASS\n", subscription);
    qmi_client_dms_get_msisdn(QMI_CLIENT_DMS(client), NULL, 5, NULL, done, NULL);
    result = wait_result();
    number_output = qmi_client_dms_get_msisdn_finish(QMI_CLIENT_DMS(client), result, &error);
    g_clear_object(&result);
    if (!number_output || !qmi_message_dms_get_msisdn_output_get_result(number_output, &error)) {
        if (g_error_matches(error, QMI_PROTOCOL_ERROR, QMI_PROTOCOL_ERROR_NOT_PROVISIONED)) {
            printf("dms_subscription=%u msisdn_present=no source_status=not-provisioned\n", subscription);
            g_clear_error(&error);
            ok = TRUE;
        }
        goto out;
    }
    if (qmi_message_dms_get_msisdn_output_get_msisdn(number_output, &number, NULL) && number && *number) {
        gboolean numeric = TRUE;
        guint digits = 0;
        for (const gchar *p = number; *p; p++) {
            if (g_ascii_isdigit(*p)) digits++;
            else if (p != number || *p != '+') numeric = FALSE;
        }
        printf("dms_subscription=%u msisdn_present=yes plausible_number=%s uk_format=%s\n", subscription,
               numeric && digits >= 8 && digits <= 15 ? "yes" : "no",
               g_str_has_prefix(number, "+44") || g_str_has_prefix(number, "44") || g_str_has_prefix(number, "07") ? "yes" : "no");
    } else {
        printf("dms_subscription=%u msisdn_present=no\n", subscription);
    }
    ok = TRUE;
out:
    if (error) g_printerr("dms_subscription=%u msisdn_query_error=%s\n", subscription, error->message);
    if (number_output) qmi_message_dms_get_msisdn_output_unref(number_output);
    if (response) qmi_message_unref(response);
    if (client) {
        qmi_device_release_client(device, client, QMI_DEVICE_RELEASE_CLIENT_FLAGS_RELEASE_CID, 5, NULL, done, NULL);
        g_clear_object(&result);
        result = wait_result();
        qmi_device_release_client_finish(device, result, NULL);
        g_clear_object(&result);
    }
    if (device && qmi_device_is_open(device)) {
        qmi_device_close_async(device, 5, NULL, done, NULL);
        g_clear_object(&result);
        result = wait_result();
        qmi_device_close_finish(device, result, NULL);
    }
    return ok;
}

static gboolean prepare_receive_only_secondary(QrtrNode *node)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GAsyncResult) result = NULL;
    g_autoptr(QmiDevice) device = NULL;
    g_autoptr(QmiClient) client = NULL;
    g_autoptr(QmiMessageUimGetCardStatusOutput) status = NULL;
    g_autoptr(QmiMessageUimChangeProvisioningSessionInput) input = NULL;
    g_autoptr(QmiMessageUimChangeProvisioningSessionOutput) changed = NULL;
    g_autoptr(GArray) aid = NULL;
    GArray *cards = NULL;
    QmiMessageUimGetCardStatusOutputCardStatusCardsElement *card;
    QmiMessageUimGetCardStatusOutputCardStatusCardsElementApplicationsElementV2 *app;
    guint16 primary = 0xffff, secondary = 0xffff;
    guint selected = 0, matches = 0;
    gboolean ok = FALSE, ready = FALSE;

    qmi_device_new_from_node(node, NULL, done, NULL);
    result = wait_result();
    device = qmi_device_new_from_node_finish(result, &error);
    g_clear_object(&result);
    if (!device) goto out;
    qmi_device_open(device, QMI_DEVICE_OPEN_FLAGS_AUTO, 5, NULL, done, NULL);
    result = wait_result();
    if (!qmi_device_open_finish(device, result, &error)) goto out;
    g_clear_object(&result);
    if (!low_power(device)) {
        g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "startup policy requires RF low-power");
        goto out;
    }
    qmi_device_allocate_client(device, QMI_SERVICE_UIM, QMI_CID_NONE, 5, NULL, done, NULL);
    result = wait_result();
    client = qmi_device_allocate_client_finish(device, result, &error);
    g_clear_object(&result);
    if (!client) goto out;
    qmi_client_uim_get_card_status(QMI_CLIENT_UIM(client), NULL, 5, NULL, done, NULL);
    result = wait_result();
    status = qmi_client_uim_get_card_status_finish(QMI_CLIENT_UIM(client), result, &error);
    g_clear_object(&result);
    if (!status || !qmi_message_uim_get_card_status_output_get_result(status, &error) ||
        !qmi_message_uim_get_card_status_output_get_card_status(status, &primary, NULL, &secondary, NULL, &cards, &error)) goto out;
    if (!cards) goto out;
    if (cards->len < 2 || g_array_index(cards, QmiMessageUimGetCardStatusOutputCardStatusCardsElement, 1).card_state == QMI_UIM_CARD_STATE_ABSENT) {
        printf("receive_only_secondary=absent_no_activation\n");
        ok = TRUE;
        goto out;
    }
    if (g_array_index(cards, QmiMessageUimGetCardStatusOutputCardStatusCardsElement, 1).card_state != QMI_UIM_CARD_STATE_PRESENT) {
        g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "secondary card has an error; refusing RF handoff");
        goto out;
    }
    if (primary == 0xffff || (primary >> 8) != 0) {
        g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "physical slot 1 must already be primary; refusing to remap subscriptions");
        goto out;
    }
    card = &g_array_index(cards, QmiMessageUimGetCardStatusOutputCardStatusCardsElement, 1);
    for (guint i = 0; i < card->applications->len; i++) {
        app = &g_array_index(card->applications, QmiMessageUimGetCardStatusOutputCardStatusCardsElementApplicationsElementV2, i);
        if (app->type == QMI_UIM_CARD_APPLICATION_TYPE_USIM) { selected = i; matches++; }
    }
    if (matches != 1 || selected > 0xff || (secondary != 0xffff && secondary != (0x100 | selected))) {
        g_printerr("secondary UIM gate: usim_count=%u selected_app=%u primary=0x%04x secondary=0x%04x expected=0x%04x\n",
                   matches, selected, primary, secondary, 0x100 | selected);
        g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "ambiguous secondary USIM/session; no remapping performed");
        goto out;
    }
    app = &g_array_index(card->applications, QmiMessageUimGetCardStatusOutputCardStatusCardsElementApplicationsElementV2, selected);
    aid = g_array_ref(app->application_identifier_value);
    ready = secondary == (0x100 | selected) && app->state == QMI_UIM_CARD_APPLICATION_STATE_READY;
    if (!inspect_data_settings(node, 2, TRUE)) goto out;
    if (!ready) {
        input = qmi_message_uim_change_provisioning_session_input_new();
        if (!qmi_message_uim_change_provisioning_session_input_set_session_change(input, QMI_UIM_SESSION_TYPE_SECONDARY_GW_PROVISIONING, TRUE, &error) ||
            !qmi_message_uim_change_provisioning_session_input_set_application_information(input, 2, aid, &error)) goto out;
        qmi_client_uim_change_provisioning_session(QMI_CLIENT_UIM(client), input, 5, NULL, done, NULL);
        result = wait_result();
        changed = qmi_client_uim_change_provisioning_session_finish(QMI_CLIENT_UIM(client), result, &error);
        g_clear_object(&result);
        if (!changed || !qmi_message_uim_change_provisioning_session_output_get_result(changed, &error)) goto out;
    }
    for (guint attempt = 0; attempt < 5 && !ready; attempt++) {
        g_clear_pointer(&status, qmi_message_uim_get_card_status_output_unref);
        qmi_client_uim_get_card_status(QMI_CLIENT_UIM(client), NULL, 5, NULL, done, NULL);
        result = wait_result();
        status = qmi_client_uim_get_card_status_finish(QMI_CLIENT_UIM(client), result, &error);
        g_clear_object(&result);
        if (!status || !qmi_message_uim_get_card_status_output_get_result(status, &error) ||
            !qmi_message_uim_get_card_status_output_get_card_status(status, &primary, NULL, &secondary, NULL, &cards, &error)) goto out;
        if (primary == 0xffff || (primary >> 8) != 0 || cards->len < 2) goto out;
        card = &g_array_index(cards, QmiMessageUimGetCardStatusOutputCardStatusCardsElement, 1);
        if (selected >= card->applications->len) goto out;
        app = &g_array_index(card->applications, QmiMessageUimGetCardStatusOutputCardStatusCardsElementApplicationsElementV2, selected);
        ready = secondary == (0x100 | selected) && app->type == QMI_UIM_CARD_APPLICATION_TYPE_USIM && app->state == QMI_UIM_CARD_APPLICATION_STATE_READY;
        if (!ready) g_usleep(200000);
    }
    if (!ready) {
        g_set_error_literal(&error, G_IO_ERROR, G_IO_ERROR_FAILED, "secondary USIM not ready; no PIN guessing or RF enable performed");
        goto out;
    }
    /* Activation may reset firmware defaults. Reassert OFF and verify it;
     * primary data settings are never written by this policy. */
    ok = inspect_data_settings(node, 2, TRUE) && low_power(device);
    if (ok) printf("receive_only_secondary=ready data=0 roaming=0 rf=low-power\n");
out:
    if (error) g_printerr("receive_only_secondary: %s\n", error->message);
    if (client) {
        qmi_device_release_client(device, client, QMI_DEVICE_RELEASE_CLIENT_FLAGS_RELEASE_CID, 5, NULL, done, NULL);
        g_clear_object(&result); result = wait_result();
        qmi_device_release_client_finish(device, result, NULL);
        g_clear_object(&result);
    }
    if (device && qmi_device_is_open(device)) {
        qmi_device_close_async(device, 5, NULL, done, NULL);
        g_clear_object(&result); result = wait_result();
        qmi_device_close_finish(device, result, NULL);
    }
    return ok;
}

int main(int argc, char **argv)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GAsyncResult) result = NULL;
    g_autoptr(QrtrBus) bus = NULL;
    QrtrNode *node;
    gboolean ok;
    gboolean restrict_secondary;
    gboolean data_settings, block_data, sms_counts, own_numbers, startup_policy;
    if (argc != 2 && argc != 3 && argc != 4) return 2;
    if (argc == 4) {
        gchar *end = NULL;
        guint64 index = g_ascii_strtoull(argv[2], &end, 10);
        if (strcmp(argv[1], "--read-secondary-sms") || !end || *end || !argv[2][0] || index > 65535 ||
            !g_path_is_absolute(argv[3])) return 2;
        private_sms_index = (gint64)index;
        private_sms_path = argv[3];
    } else if (argc == 3) {
        gchar *end = NULL;
        guint64 duration = g_ascii_strtoull(argv[2], &end, 10);
        if ((strcmp(argv[1], "--watch-secondary-sms") && strcmp(argv[1], "--watch-secondary-sms-primary")) || !end || *end || duration < 1 || duration > 300) return 2;
        watch_seconds = duration;
    }
    live_read_only = !strcmp(argv[1], "--live-inspect") || !strcmp(argv[1], "--live-data-settings") || !strcmp(argv[1], "--live-sms-counts") || !strcmp(argv[1], "--live-own-numbers") || !strcmp(argv[1], "--live-sms-status") || !strcmp(argv[1], "--watch-secondary-sms") || !strcmp(argv[1], "--watch-secondary-sms-primary");
    if (private_sms_index >= 0) live_read_only = TRUE;
    startup_policy = !strcmp(argv[1], "--prepare-receive-only-secondary");
    if (!check_host(startup_policy)) return 2;
    restrict_secondary = !strcmp(argv[1], "--secondary-cs-only");
    block_data = !strcmp(argv[1], "--block-secondary-data");
    data_settings = block_data || !strcmp(argv[1], "--offline-data-settings") || !strcmp(argv[1], "--live-data-settings");
    sms_counts = !strcmp(argv[1], "--offline-sms-counts") || !strcmp(argv[1], "--live-sms-counts");
    prepare_secondary_sms = !strcmp(argv[1], "--prepare-secondary-sms-storage");
    sms_status = !strcmp(argv[1], "--live-sms-status") || !strcmp(argv[1], "--offline-sms-status");
    watch_primary_client = !strcmp(argv[1], "--watch-secondary-sms-primary");
    watch_secondary_sms = !strcmp(argv[1], "--watch-secondary-sms") || watch_primary_client;
    own_numbers = !strcmp(argv[1], "--offline-own-numbers") || !strcmp(argv[1], "--live-own-numbers");
    if (!startup_policy && !restrict_secondary && !data_settings && !sms_counts && !sms_status && !prepare_secondary_sms && !own_numbers && !live_read_only && strcmp(argv[1], "--offline-inspect")) return 2;
    loop = g_main_loop_new(NULL, FALSE);
    qrtr_bus_new(3000, NULL, done, NULL);
    result = wait_result();
    bus = qrtr_bus_new_finish(result, &error);
    if (!bus || !(node = qrtr_bus_peek_node(bus, 0))) return 3;
    if (startup_policy) {
        ok = prepare_receive_only_secondary(node);
    } else if (private_sms_index >= 0 || prepare_secondary_sms || watch_secondary_sms) {
        ok = inspect_sms_storage(node, 1);
    } else if (own_numbers) {
        ok = inspect_own_number(node, 1);
        ok = inspect_own_number(node, 2) && ok;
    } else if (sms_counts || sms_status) {
        ok = inspect_sms_storage(node, 0);
        ok = inspect_sms_storage(node, 1) && ok;
    } else if (data_settings) {
        ok = inspect_data_settings(node, 1, FALSE);
        if (ok) ok = inspect_data_settings(node, 2, block_data);
        if (ok && block_data) ok = inspect_data_settings(node, 1, FALSE);
    } else {
        ok = inspect_subscription(node, 0, FALSE);
        if (ok) ok = inspect_subscription(node, 1, restrict_secondary);
        if (ok && restrict_secondary) ok = inspect_subscription(node, 0, FALSE);
    }
    g_main_loop_unref(loop);
    return ok ? 0 : 1;
}
