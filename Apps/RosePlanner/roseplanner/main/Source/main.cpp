#include "RosePlannerApp.h"
#include "PlannerCaldav.h"

#include <app/event.h>
#include <app/scheduler.h>
#include <lvgl/lvgl.h>
#include <tactility/check.h>

extern "C" int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    RosePlannerContext context;
    context.appInstanceId = app_scheduler_current_app_id();
    context.today = todayLocal();
    context.shownYear = context.today.year;
    context.shownMonth = context.today.month;
    context.selected = context.today;

    TaskEventGroup eventGroup {};
    task_event_group_construct(&eventGroup);

    uint32_t caldavBit = 0;
    check(task_event_group_claim_bit(&eventGroup, &caldavBit) == ERROR_NONE);
    PlannerCaldavWorker caldavWorker;
    caldavWorker.init(&eventGroup, caldavBit);
    context.caldav = &caldavWorker;

    AppEventSubscription subscription {};
    check(app_event_subscribe(&subscription, &eventGroup) == ERROR_NONE);

    context.window = window_manager_create_ext(
        context.appInstanceId,
        rosePlannerCreateWidgets,
        rosePlannerDestroyWidgets,
        &context
    );

    bool shouldClose = false;
    while (!shouldClose) {
        uint32_t flags = 0;
        task_event_group_wait_any(&eventGroup, &flags, portMAX_DELAY);
        if ((flags & caldavBit) != 0) {
            lvgl_lock();
            rosePlannerHandleCaldavDone(&context);
            lvgl_unlock();
        }

        AppEvent event {};
        while (app_event_poll(&subscription, &event) == ERROR_NONE) {
            if (event.type == APP_EVENT_CLOSE) {
                shouldClose = true;
                break;
            }
        }
    }

    caldavWorker.cancel();
    window_manager_remove(context.window);
    check(app_event_unsubscribe(&subscription) == ERROR_NONE);
    task_event_group_release_bit(&eventGroup, caldavBit);
    task_event_group_destruct(&eventGroup);
    return 0;
}
