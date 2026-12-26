#pragma once
#include <dd/dd_api.h>

/* BR-only, build-pinned names indexed by DD_ENUM_STAT/SOURCE/DURATION/RULE.
 * Sources retain bsrc_. Out-of-range: 0 / NULL. No actor pointers or writes. */
#define DD_SERVICE_BR_CATALOG "br.catalog"
#define DD_SERVICE_BR_CATALOG_VERSION 1u
typedef struct DDBrCatalog {
    DDServiceHeader header;
    uint32_t(DD_CALL* count)(uint32_t table);
    const char*(DD_CALL* name)(uint32_t table, uint32_t index);
} DDBrCatalog;
/* Execution markers only. No inferred turn changes or stable actor handles.
 * 'name' is the topic name, 'accepted' only exists on retreat. */
#define DD_BR_FLOW_TOPICS \
    "br.flow.skill.post", "br.flow.hit.post", "br.flow.miss.post", \
    "br.flow.round.post", "br.flow.queue_scan.post", "br.flow.restore.post", \
    "br.flow.retreat.post", "br.flow.skip.post", "br.flow.effect.post"

/* Optional name-only topics: registration and main-thread delivery only. */
#define DD_BR_EXTRA_TOPICS \
    "native.BattleAttackEvent", "native.BattleDestroyedEvent", "native.DeathDamageEvent", \
    "native.ActorDazedEvent", "native.RaidStartEvent"

/* Black Reliquary Steam Win32 observer profile. DD_SERVICE_EVENTS, plugin scope.
 * All topics are optional, POST, main thread, read-only and not cancellable.
 * The first segment after 'call' names the virtual table, not a character ID.
 * buff_add has only guid (integer, zero valid, scoped to one actor). Other calls:
 * input: float at entry; returned: native float return for non-damage calls.
 * Neither is an HP delta. Delivery means a normally returned virtual call,
 * not an observed hit or a guarantee that the target changed. */
#define DD_BR_CALL_TOPICS \
    "br.call.hero.damage.post", "br.call.monster.damage.post", \
    "br.call.hero.heal.post", "br.call.monster.heal.post", \
    "br.call.hero.stress.post", "br.call.monster.stress.post", \
    "br.call.hero.relief.post", "br.call.monster.relief.post", \
    "br.call.hero.buff_add.post", "br.call.monster.buff_add.post"
