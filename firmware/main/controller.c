/*
 * Controllo delle prese in base al surplus fotovoltaico (vedi docs/it/CONTROLLO.md)
 *
 * Ogni secondo, sulle prese abilitate:
 *  - misura assente da più di 10 s       -> spegne le prese in automatico
 *  - prelievo > shed_w per 2 s           -> stacca subito la presa a priorità più bassa (limite contatore)
 *  - surplus sufficiente per on_delay_s  -> accende la presa a priorità più alta che ci sta nel surplus;
 *                                           una presa mai misurata viene provata con surplus >= probe_min_w;
 *                                           se ci sta solo spegnendo prese meno importanti, le spegne,
 *                                           aspetta SWAP_SETTLE_S e poi accende quella più importante
 *  - prelievo > off_import_w per off_delay_s -> spegne la presa a priorità più bassa
 *  - tempi minimi di acceso/spento per non far battere relè e contattori
 * Dopo ogni accensione misura di quanto è salito il consumo della casa:
 *  - nessun aumento significativo -> la presa "non assorbe" (vuota, spenta, in temperatura): si riprova più tardi
 *  - altrimenti aggiorna la potenza misurata della presa (salvata in NVS)
 *  - se durante la misura si preleva per motivi esterni alla presa (cala il sole, si accende altro)
 *    oltre off_import_w per off_delay_s, la misura viene interrotta e la presa spenta
 */

#include "controller.h"
#include "lang.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "meter.h"
#include "relay.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "CTRL";

#define MEASURE_TIMEOUT_S  10
#define SHED_CONFIRM_S     2
#define LEARN_SETTLE_S     30
#define LEARN_SAMPLES      60
#define BASELINE_SAMPLES   30
#define IDLE_RATIO         0.3f    // presa nota: assorbe meno del 30% della sua potenza -> non assorbe
#define IDLE_MIN_W         50.0f   // presa mai misurata: aumento sotto 50 W -> non assorbe
#define LEARN_WEIGHT       0.3f
#define SWAP_SETTLE_S      10      // scambio: attesa tra lo spegnimento delle meno importanti e l'accensione
#define BASELINE_MIN       5       // campioni minimi dopo l'ultima commutazione per misurare una presa

typedef struct {
    bool on;
    int64_t changed_us;        // 0 = mai commutata dall'avvio
    bool idle;
    int64_t idle_until_us;
    bool probing;
    learn_state_t learn;
    int64_t learn_t0_us;
    float baseline;
    float samples[LEARN_SAMPLES];
    int n;
    uint32_t epoch_at_start;
    int last_delta;
} load_rt_t;

static SemaphoreHandle_t lock;
static controller_status_t status;
static load_rt_t rt[LOAD_COUNT];
static volatile int forget_request = -1;    // richiesta dalla pagina web
static uint32_t switch_epoch;               // aumenta a ogni commutazione
static float history[BASELINE_SAMPLES];     // potenza di riferimento degli ultimi secondi
static int history_n, history_pos;
static int samples_since_switch;            // campioni raccolti dall'ultima commutazione
static int swap_pending = -1;               // presa da accendere al termine di uno scambio
static int64_t swap_t0_us;

static int64_t now_us(void) { return esp_timer_get_time(); }
static int secs_since(int64_t t) { return (int)((now_us() - t) / 1000000); }

static void log_event(const char *fmt, ...)
{
    char msg[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    ESP_LOGI(TAG, "%s", msg);

    xSemaphoreTake(lock, portMAX_DELAY);
    memmove(&status.log[1], &status.log[0], sizeof(status.log[0]) * (CONTROLLER_LOG_LEN - 1));
    status.log[0].t_s = now_us() / 1000000;
    strncpy(status.log[0].msg, msg, sizeof(status.log[0].msg) - 1);
    status.log[0].msg[sizeof(status.log[0].msg) - 1] = 0;
    if (status.log_count < CONTROLLER_LOG_LEN) status.log_count++;
    xSemaphoreGive(lock);
}

static float median(const float *v, int n)
{
    float tmp[LEARN_SAMPLES > BASELINE_SAMPLES ? LEARN_SAMPLES : BASELINE_SAMPLES];
    memcpy(tmp, v, n * sizeof(float));
    for (int i = 1; i < n; i++) {          // insertion sort, n <= 60
        float x = tmp[i];
        int j = i - 1;
        while (j >= 0 && tmp[j] > x) { tmp[j + 1] = tmp[j]; j--; }
        tmp[j + 1] = x;
    }
    return (n % 2) ? tmp[n / 2] : 0.5f * (tmp[n / 2 - 1] + tmp[n / 2]);
}

// Mediana degli ultimi k campioni di riferimento (k = 0: tutti)
static float recent_median(int k)
{
    if (k > history_n) k = history_n;
    float v[BASELINE_SAMPLES];
    for (int t = 0; t < k; t++) v[t] = history[(history_pos - 1 - t + BASELINE_SAMPLES) % BASELINE_SAMPLES];
    return median(v, k);
}

// Indici delle prese ordinati per priorità (1 = più importante)
static void priority_order(const settings_t *s, int order[LOAD_COUNT])
{
    for (int i = 0; i < LOAD_COUNT; i++) order[i] = i;
    for (int i = 1; i < LOAD_COUNT; i++) {
        int x = order[i], j = i - 1;
        while (j >= 0 && s->load[order[j]].priority > s->load[x].priority) { order[j + 1] = order[j]; j--; }
        order[j + 1] = x;
    }
}

static const char *load_name(const settings_t *s, int i)
{
    return s->load[i].name;
}

static bool set_load(const settings_t *s, int i, bool on, const char *reason)
{
    if (relay_set(i + 1, on) != ESP_OK) {
        log_event(TR("%s: errore relè", "%s: relay error"), load_name(s, i));
        return false;
    }
    rt[i].on = on;
    rt[i].changed_us = now_us();
    switch_epoch++;
    log_event("%s %s: %s", load_name(s, i), on ? TR("ACCESA", "ON") : TR("spenta", "off"), reason);

    // Riferimento: solo i campioni presi dopo l'ultima commutazione di qualsiasi presa,
    // altrimenti un carico appena spento falserebbe la misura.
    int k = samples_since_switch < history_n ? samples_since_switch : history_n;
    samples_since_switch = 0;
    rt[i].learn = LEARN_IDLE;
    if (!on) rt[i].probing = false;
    if (on && k < BASELINE_MIN) {
        rt[i].probing = false;
        log_event(TR("%s: non misurata, commutazione troppo vicina", "%s: not measured, another switch too close"), load_name(s, i));
    }
    if (on && k >= BASELINE_MIN) {
        rt[i].baseline = recent_median(k);
        rt[i].learn = LEARN_SETTLE;
        rt[i].learn_t0_us = now_us();
        rt[i].epoch_at_start = switch_epoch;
    }
    return true;
}

// Prese meno importanti di i, accese in AUTO, misurate e accese da almeno min_on_s, scelte dalla
// priorità più bassa finché liberano almeno need_w. Restituisce la maschera e la potenza liberata.
static int swap_victims(const settings_t *s, const int order[LOAD_COUNT], int i, float need_w, float *freed_w)
{
    int mask = 0;
    float freed = 0;
    for (int k = LOAD_COUNT - 1; k >= 0 && freed < need_w; k--) {
        int v = order[k];
        const load_cfg_t *c = &s->load[v];
        if (v == i || !rt[v].on || c->mode != LOAD_MODE_AUTO || !c->learned) continue;
        if (c->priority <= s->load[i].priority) continue;
        if (secs_since(rt[v].changed_us) < s->min_on_s) continue;
        mask |= 1 << v;
        freed += c->power_w;
    }
    *freed_w = freed;
    return mask;
}

static void finish_learning(int i, const settings_t *s, const int order[LOAD_COUNT], float grid_now)
{
    float m = median(rt[i].samples, rt[i].n);
    float delta = m - rt[i].baseline;
    const load_cfg_t *c = &s->load[i];
    bool was_probe = rt[i].probing;
    rt[i].last_delta = (int)delta;
    rt[i].learn = LEARN_IDLE;
    rt[i].probing = false;

    float idle_threshold = c->learned ? IDLE_RATIO * c->power_w : IDLE_MIN_W;
    if (delta < idle_threshold) {
        rt[i].idle = true;
        rt[i].idle_until_us = now_us() + (int64_t)s->idle_retry_s * 1000000;
        log_event(TR("%s non assorbe (%+d W), riprovo tra %d min", "%s not drawing (%+d W), retry in %d min"), c->name, (int)delta, s->idle_retry_s / 60);
        if (c->mode == LOAD_MODE_AUTO) set_load(s, i, false, TR("non assorbe", "not drawing"));
        return;
    }

    settings_t upd = *s;
    load_cfg_t *u = &upd.load[i];
    int old = u->power_w;
    int learned = u->learned ? (int)((1 - LEARN_WEIGHT) * old + LEARN_WEIGHT * delta) : (int)delta;
    u->power_w = learned;
    u->learned = 1;
    if (!c->learned || fabsf((float)(learned - old)) > 0.03f * old) {
        settings_set(&upd);
    }
    log_event(TR("%s assorbe %d W (stima %d W)", "%s draws %d W (estimate %d W)"), c->name, (int)delta, learned);

    // Fine della prova: se ora si preleva dalla rete, si spengono prima le prese meno importanti,
    // se bastano ad annullare il prelievo; altrimenti si spegne quella appena provata.
    if (was_probe && c->mode == LOAD_MODE_AUTO && grid_now > s->off_import_w) {
        float freed;
        int mask = swap_victims(&upd, order, i, grid_now, &freed);
        if (freed >= grid_now) {
            char why[48];
            snprintf(why, sizeof(why), TR("scambio per %s", "swap for %s"), c->name);
            for (int v = 0; v < LOAD_COUNT; v++) {
                if (mask & (1 << v)) set_load(s, v, false, why);
            }
        } else {
            set_load(s, i, false, TR("prova finita, surplus insufficiente", "test done, surplus too low"));
        }
    }
}

static void update_learning(float ref, bool ref_ok, const settings_t *s, const int order[LOAD_COUNT], float grid_now)
{
    for (int i = 0; i < LOAD_COUNT; i++) {
        load_rt_t *b = &rt[i];
        if (b->learn == LEARN_IDLE) continue;
        if (!b->on || b->epoch_at_start != switch_epoch) {
            b->learn = LEARN_IDLE;   // un'altra commutazione falserebbe la misura
            b->probing = false;
            log_event(TR("%s: misura annullata", "%s: measurement cancelled"), load_name(s, i));
            continue;
        }
        if (b->learn == LEARN_SETTLE && secs_since(b->learn_t0_us) >= LEARN_SETTLE_S) {
            b->learn = LEARN_MEASURE;
            b->n = 0;
        } else if (b->learn == LEARN_MEASURE && ref_ok) {
            b->samples[b->n++] = ref;
            if (b->n >= LEARN_SAMPLES) finish_learning(i, s, order, grid_now);
        }
    }
}

// Presa accesa a priorità più bassa (eventualmente solo in AUTO e accesa da almeno min_on_s)
static int lowest_priority_on(const settings_t *s, const int order[LOAD_COUNT], bool auto_only, int min_on_s)
{
    for (int k = LOAD_COUNT - 1; k >= 0; k--) {
        int i = order[k];
        if (!rt[i].on) continue;
        if (auto_only && s->load[i].mode != LOAD_MODE_AUTO) continue;
        if (min_on_s > 0 && secs_since(rt[i].changed_us) < min_on_s) continue;
        return i;
    }
    return -1;
}

static bool off_long_enough(int i, const settings_t *s)
{
    return rt[i].changed_us == 0 || secs_since(rt[i].changed_us) >= s->min_off_s;
}

static void controller_task(void *arg)
{
    int on_timer = 0, off_timer = 0, shed_timer = 0, abort_timer = 0;
    bool shedding = false;
    TickType_t wake = xTaskGetTickCount();

    while (1) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(1000));

        settings_t s;
        meter_data_t m;
        settings_get(&s);
        meter_get(&m);
        int order[LOAD_COUNT];
        priority_order(&s, order);

        // Richiesta di rimisurare una presa
        int f = forget_request;
        if (f >= 0 && f < LOAD_COUNT) {
            forget_request = -1;
            s.load[f].learned = 0;
            s.load[f].power_w = 0;
            settings_set(&s);
            rt[f].idle = false;
            log_event(TR("%s: potenza dimenticata, verrà riprovata", "%s: power forgotten, will be tested again"), s.load[f].name);
        }

        bool measure_ok = m.grid_updated_us != 0 && secs_since(m.grid_updated_us) < MEASURE_TIMEOUT_S;
        bool ref_ok = measure_ok && !isnan(m.house_w);
        float ref = ref_ok ? m.house_w : m.grid_w;   // senza FV si usa la rete (più rumorosa)
        if (measure_ok) {
            history[history_pos] = ref;
            history_pos = (history_pos + 1) % BASELINE_SAMPLES;
            if (history_n < BASELINE_SAMPLES) history_n++;
            samples_since_switch++;
        }
        update_learning(ref, measure_ok, &s, order, m.grid_w);
        settings_get(&s);   // potenze eventualmente aggiornate
        priority_order(&s, order);

        for (int i = 0; i < LOAD_COUNT; i++) {
            if (rt[i].idle && now_us() >= rt[i].idle_until_us) {
                rt[i].idle = false;
                log_event(TR("%s: torno a provarla", "%s: testing it again"), s.load[i].name);
            }
        }

        // Prese non usate o in modalità manuale
        for (int i = 0; i < LOAD_COUNT; i++) {
            const load_cfg_t *c = &s.load[i];
            if ((!c->enabled || c->mode == LOAD_MODE_OFF) && rt[i].on) {
                set_load(&s, i, false, c->enabled ? TR("manuale OFF", "manual OFF") : TR("presa disabilitata", "outlet disabled"));
            } else if (c->enabled && c->mode == LOAD_MODE_ON && !rt[i].on && !shedding && off_long_enough(i, &s)) {
                set_load(&s, i, true, TR("manuale ON", "manual ON"));
            }
        }

        bool learning = false;
        for (int i = 0; i < LOAD_COUNT; i++) learning |= rt[i].learn != LEARN_IDLE;

        const char *state_msg;
        int candidate = -1;
        if (!measure_ok) {
            for (int i = 0; i < LOAD_COUNT; i++) {
                if (rt[i].on && s.load[i].mode == LOAD_MODE_AUTO) set_load(&s, i, false, TR("misura assente", "no measurement"));
            }
            on_timer = off_timer = shed_timer = abort_timer = 0;
            swap_pending = -1;
            state_msg = TR("MISURA ASSENTE", "NO MEASUREMENT");
        } else {
            float grid = m.grid_w;
            float surplus = -grid;

            // 1) Distacco per non superare il limite del contatore
            shed_timer = (grid > s.shed_w) ? shed_timer + 1 : 0;
            if (shed_timer >= SHED_CONFIRM_S) {
                int victim = lowest_priority_on(&s, order, true, 0);
                if (victim < 0) victim = lowest_priority_on(&s, order, false, 0);
                if (victim >= 0) {
                    char why[40];
                    snprintf(why, sizeof(why), TR("distacco, prelievo %d W", "shedding, import %d W"), (int)grid);
                    set_load(&s, victim, false, why);
                }
                shed_timer = 0;
                on_timer = 0;
                shedding = true;
            } else if (grid < s.shed_w - 300) {
                shedding = false;
            }

            // 2a) Scambio in corso: le prese meno importanti sono state spente, ora si accende
            //     quella più importante, misurandola rispetto al consumo dopo lo spegnimento.
            if (swap_pending >= 0) {
                int i = swap_pending;
                const load_cfg_t *c = &s.load[i];
                if (shedding || !c->enabled || c->mode != LOAD_MODE_AUTO || rt[i].on) {
                    swap_pending = -1;
                } else if (secs_since(swap_t0_us) >= SWAP_SETTLE_S) {
                    swap_pending = -1;
                    if (surplus >= c->power_w + s.margin_w) {
                        char why[40];
                        snprintf(why, sizeof(why), TR("scambio, surplus %d W", "swap, surplus %d W"), (int)surplus);
                        set_load(&s, i, true, why);
                    } else {
                        log_event(TR("%s: scambio annullato, surplus %d W", "%s: swap cancelled, surplus %d W"), c->name, (int)surplus);
                    }
                    on_timer = off_timer = 0;
                }
            }
            bool busy = learning || swap_pending >= 0;

            // 2b) Accensione: la presa a priorità più alta che ci sta nel surplus, eventualmente
            //     spegnendo prese meno importanti. Mentre si misura una presa non se ne accendono
            //     altre (falserebbero la misura).
            int swap_mask = 0;
            if (!shedding && !busy) {
                for (int k = 0; k < LOAD_COUNT && candidate < 0; k++) {
                    int i = order[k];
                    const load_cfg_t *c = &s.load[i];
                    if (!c->enabled || c->mode != LOAD_MODE_AUTO || rt[i].on || rt[i].idle || !off_long_enough(i, &s)) continue;
                    if (!c->learned) {
                        if (surplus >= s.probe_min_w) candidate = i;
                        continue;
                    }
                    float need = c->power_w + s.margin_w;
                    if (surplus >= need) {
                        candidate = i;
                        continue;
                    }
                    float freed;
                    int mask = swap_victims(&s, order, i, need - surplus, &freed);
                    if (mask && surplus + freed >= need) {
                        candidate = i;
                        swap_mask = mask;
                    }
                }
            }
            on_timer = (candidate >= 0) ? on_timer + 1 : 0;
            if (candidate >= 0 && swap_mask && on_timer >= s.on_delay_s) {
                char why[48];
                snprintf(why, sizeof(why), TR("scambio per %s", "swap for %s"), s.load[candidate].name);
                for (int v = 0; v < LOAD_COUNT; v++) {
                    if (swap_mask & (1 << v)) set_load(&s, v, false, why);
                }
                swap_pending = candidate;
                swap_t0_us = now_us();
                on_timer = off_timer = 0;
            } else if (candidate >= 0 && on_timer >= s.on_delay_s) {
                char why[40];
                bool probe = !s.load[candidate].learned;
                snprintf(why, sizeof(why), probe ? TR("prova, surplus %d W", "test, surplus %d W") : "surplus %d W", (int)surplus);
                rt[candidate].probing = probe;
                set_load(&s, candidate, true, why);
                on_timer = off_timer = 0;
            }

            // 2c) Misura interrotta: durante una misura lo spegnimento per prelievo è sospeso, ma se si
            //     preleva per motivi che non dipendono dalla presa in misura (cala il sole, si accende
            //     altro in casa) non ha senso aspettare i ~90 s della misura: la presa viene spenta.
            //     Prelievo "esterno":
            //      - presa già misurata: prelievo meno la sua potenza nota;
            //      - presa in prova (potenza ignota): consumo della casa prima dell'accensione meno il
            //        FV attuale, cioè il prelievo che ci sarebbe senza la presa. Serve il misuratore FV.
            //     Così una presa grande provata con poco surplus non viene interrotta dal suo stesso
            //     consumo: in quel caso decide la fine della prova (finish_learning).
            int meas = -1;
            for (int i = 0; i < LOAD_COUNT; i++) {
                if (rt[i].learn != LEARN_IDLE && s.load[i].mode == LOAD_MODE_AUTO) meas = i;
            }
            float external = NAN;
            if (meas >= 0) {
                if (s.load[meas].learned) external = grid - s.load[meas].power_w;
                else if (ref_ok) external = rt[meas].baseline - m.pv_w;
            }
            abort_timer = (!isnan(external) && external > s.off_import_w) ? abort_timer + 1 : 0;
            if (abort_timer >= s.off_delay_s) {
                char why[48];
                snprintf(why, sizeof(why), TR("misura interrotta, prelievo %d W", "measurement stopped, import %d W"), (int)grid);
                set_load(&s, meas, false, why);
                abort_timer = off_timer = 0;
            }

            // 3) Spegnimento quando si preleva: la presa a priorità più bassa.
            //    Durante una misura si aspetta che finisca o che venga interrotta (sopra);
            //    resta comunque attivo il distacco.
            off_timer = (grid > s.off_import_w && !learning && swap_pending < 0) ? off_timer + 1 : 0;
            if (off_timer >= s.off_delay_s) {
                int victim = lowest_priority_on(&s, order, true, s.min_on_s);
                if (victim >= 0) {
                    char why[40];
                    snprintf(why, sizeof(why), TR("prelievo %d W", "import %d W"), (int)grid);
                    set_load(&s, victim, false, why);
                    off_timer = 0;
                }
            }

            learning = false;
            for (int i = 0; i < LOAD_COUNT; i++) learning |= rt[i].learn != LEARN_IDLE;
            state_msg = shedding ? TR("DISTACCO", "SHEDDING") : learning ? TR("Misura presa", "Measuring outlet")
                      : swap_pending >= 0 ? TR("Scambio prese", "Swapping outlets")
                      : (grid < 0 ? TR("Immissione", "Export") : TR("Prelievo", "Import"));
        }

        // Stato pubblico
        xSemaphoreTake(lock, portMAX_DELAY);
        status.measure_ok = measure_ok;
        status.shedding = shedding;
        status.swapping = swap_pending >= 0;
        status.on_timer_s = on_timer;
        status.off_timer_s = off_timer;
        status.next_candidate = swap_pending >= 0 ? swap_pending : candidate;
        snprintf(status.status, sizeof(status.status), "%s%s", m.sim ? "SIM " : "", state_msg);
        for (int i = 0; i < LOAD_COUNT; i++) {
            load_status_t *b = &status.load[i];
            const load_cfg_t *c = &s.load[i];
            memcpy(b->name, c->name, LOAD_NAME_LEN);
            b->enabled = c->enabled;
            b->priority = c->priority;
            b->mode = c->mode;
            b->on = rt[i].on;
            b->idle = rt[i].idle;
            b->idle_remaining_s = rt[i].idle ? (int)((rt[i].idle_until_us - now_us()) / 1000000) : 0;
            b->power_w = c->power_w;
            b->learned = c->learned;
            b->probing = rt[i].probing;
            b->learn = rt[i].learn;
            b->since_s = rt[i].changed_us ? secs_since(rt[i].changed_us) : -1;
            b->last_delta_w = rt[i].last_delta;
            int wait = (!rt[i].on && rt[i].changed_us) ? s.min_off_s - secs_since(rt[i].changed_us) : 0;
            b->wait_on_s = wait > 0 ? wait : 0;
        }
        xSemaphoreGive(lock);
    }
}

esp_err_t controller_start(void)
{
    lock = xSemaphoreCreateMutex();
    memset(&status, 0, sizeof(status));
    memset(rt, 0, sizeof(rt));
    status.next_candidate = -1;
    for (int i = 0; i < LOAD_COUNT; i++) rt[i].on = relay_get(i + 1);
    log_event(TR("Controllo prese avviato", "Outlet control started"));
    xTaskCreate(controller_task, "controller", 8192, NULL, 5, NULL);
    return ESP_OK;
}

void controller_get(controller_status_t *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = status;
    xSemaphoreGive(lock);
}

void controller_forget_load(int index)
{
    if (index >= 0 && index < LOAD_COUNT) forget_request = index;
}
