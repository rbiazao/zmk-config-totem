/*
 * Garante que cada metade consiga acordar do sono profundo mesmo que tenha
 * dormido com uma tecla presa (por exemplo, apertada pelo estojo).
 *
 * Enquanto há tecla presa, a matriz do ZMK fica em varredura, com as
 * interrupções das linhas desativadas. O contador do sono só olha para eventos
 * novos, então o ZMK desliga o chip nesse estado e nenhuma tecla o acorda.
 * Aqui as linhas são armadas de novo logo antes do desligamento.
 */

#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>

#include <zmk/event_manager.h>
#include <zmk/events/activity_state_changed.h>

#define KSCAN DT_CHOSEN(zmk_kscan)

BUILD_ASSERT(DT_ENUM_HAS_VALUE(KSCAN, diode_direction, col2row),
             "Este arquivo supõe colunas como saídas e linhas como entradas");

static const struct gpio_dt_spec rows[] = {
    DT_FOREACH_PROP_ELEM_SEP(KSCAN, row_gpios, GPIO_DT_SPEC_GET_BY_IDX, (, ))};
static const struct gpio_dt_spec cols[] = {
    DT_FOREACH_PROP_ELEM_SEP(KSCAN, col_gpios, GPIO_DT_SPEC_GET_BY_IDX, (, ))};

// Tempo para o nível das linhas estabilizar depois de mexer numa coluna.
#define SETTLE_US 10

static void set_col(size_t col, bool active) {
    gpio_pin_set_dt(&cols[col], active);
    k_busy_wait(SETTLE_US);
}

static bool any_row_active(void) {
    for (size_t r = 0; r < ARRAY_SIZE(rows); r++) {
        if (gpio_pin_get_dt(&rows[r]) > 0) {
            return true;
        }
    }
    return false;
}

static void arm_wakeup(void) {
    bool held[ARRAY_SIZE(cols)];
    bool all_held = true;

    for (size_t c = 0; c < ARRAY_SIZE(cols); c++) {
        set_col(c, false);
    }

    for (size_t c = 0; c < ARRAY_SIZE(cols); c++) {
        set_col(c, true);
        held[c] = any_row_active();
        set_col(c, false);
        all_held = all_held && held[c];
    }

    // Uma coluna com tecla presa fica desligada durante o sono: ligada, ela
    // gastaria bateria a noite toda pelo resistor da linha. As outras bastam
    // para acordar. Só se todas tiverem tecla presa é preciso ligar todas.
    for (size_t c = 0; c < ARRAY_SIZE(cols); c++) {
        set_col(c, all_held || !held[c]);
    }

    // Arma cada linha para o oposto do nível atual. Armar para o nível em que
    // ela já está acordaria o chip na mesma hora.
    for (size_t r = 0; r < ARRAY_SIZE(rows); r++) {
        const bool active = gpio_pin_get_dt(&rows[r]) > 0;
        gpio_pin_interrupt_configure_dt(&rows[r],
                                        active ? GPIO_INT_LEVEL_INACTIVE : GPIO_INT_LEVEL_ACTIVE);
    }
}

static int on_activity_state(const zmk_event_t *eh) {
    const struct zmk_activity_state_changed *ev = as_zmk_activity_state_changed(eh);

    if (ev && ev->state == ZMK_ACTIVITY_SLEEP) {
        // Sem a trava, uma tecla apertada no meio da leitura faria o ZMK
        // desativar as linhas que acabaram de ser armadas.
        const unsigned int key = irq_lock();
        arm_wakeup();
        irq_unlock(key);
    }

    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(acordar_com_tecla_presa, on_activity_state);
ZMK_SUBSCRIPTION(acordar_com_tecla_presa, zmk_activity_state_changed);
