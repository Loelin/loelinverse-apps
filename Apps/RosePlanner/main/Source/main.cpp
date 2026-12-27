#include "RosePlannerApp.h"

#include <app/event.h>
#include <app/scheduler.h>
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
        task_event_group_wait_any(&eventGroup, nullptr, portMAX_DELAY);

        AppEvent event {};
        while (app_event_poll(&subscription, &event) == ERROR_NONE) {
            if (event.type == APP_EVENT_CLOSE) {
                shouldClose = true;
                break;
            }
        }
    }

    window_manager_remove(context.window);
    check(app_event_unsubscribe(&subscription) == ERROR_NONE);
    task_event_group_destruct(&eventGroup);
    return 0;
}
