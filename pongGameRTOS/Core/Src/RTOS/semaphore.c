#include "common.h"


//inclusion de librerias .h

//declaracion funciones privadas

//definicion y tipos privados

//definicion funciones privadas

//definicion funciones publicas
/***
 * @brief Initializes the semaphore with the specified maximum count and initial count.
 * @details This function initializes the semaphore with the specified maximum count and initial count.
 * @param semaphore Semaphore handler
 * @param maxCount Maximum count of the semaphore
 * @param initialCount Initial count of the semaphore
 * @return Result of the operation
 */
u16 semaphoreInit(semaphoreHandler_t semaphore, u16 maxCount, u16 initialCount){
    if(semaphore == NULL){
        return SEMAPHORE_ERROR_NULL_PARAM;
    }
    if(maxCount == 0){
        return SEMAPHORE_ERROR_INVALID_PARAM;
    }
    if(initialCount > maxCount){
        initialCount = maxCount; //limitar el valor inicial al valor maximo
    }
    semaphore->count = initialCount;
    semaphore->maxCount = maxCount;
    return queueInit(&semaphore->waitQueue);
}

/***
 * @brief Locks the semaphore and blocks the current task if the semaphore is unavailable.
 * @details This function locks the semaphore and blocks the current task if the semaphore is unavailable.
 * @param semaphore Semaphore handler
 * @return Result of the operation
 */
u16 semaphoreLock(semaphoreHandler_t semaphore){//take
    u16 res = SEMAPHORE_ERROR_NULL_PARAM;
    if(semaphore != NULL){
        u8 callScheduler = FALSE;
        portableDisableInterrupts();
        if(semaphore->count >= semaphore->maxCount){
            TCBHandle_t currentTask = schedulerGetCurrentTask();
            if(currentTask != NULL){
                currentTask->taskStatus = TASK_BLOCKED;
                currentTask->taskQueueElement.data = (pv)currentTask;
                res = enqueue(&semaphore->waitQueue, &currentTask->taskQueueElement);
                if(res != QUEUE_OK){
                    currentTask->taskStatus = TASK_RUNNING;
                } else {
                    callScheduler = TRUE;
                }
            } else {
                res = SEMAPHORE_ERROR_NULL_PARAM; 
            }
        }else{
            semaphore->count++;
            res = SEMAPHORE_OK;
        }
        portableEnableInterrupts();
        if(callScheduler){
            portableCallScheduller();
        }
    }
    return res;
}

/***
 * @brief Unlocks the semaphore and wakes up any tasks waiting for it.
 * @details This function unlocks the semaphore and wakes up any tasks that are waiting for it.
 * @param semaphore Semaphore handler
 * @return Result of the operation
 */
u16 semaphoreUnlock(semaphoreHandler_t semaphore){//release
    u16 res = SEMAPHORE_ERROR_NULL_PARAM;
    if(semaphore != NULL){
        u8 callScheduler = FALSE;
        portableDisableInterrupts();
        if(semaphore->count >= semaphore->maxCount){
            if(getQueueSize(&semaphore->waitQueue) > 0){
                queueElementHandle_t element = NULL;
                res = dequeue(&semaphore->waitQueue, &element);
                if(res == QUEUE_OK){
                    if(element != NULL){
                        TCBHandle_t taskToWakeUp = (TCBHandle_t)element->data;
                        if(taskToWakeUp != NULL){
                            res = schedulerAddTaskToReadyQueue(taskToWakeUp);
                            if(res == SCHEDULER_OK){
                                TCBHandle_t currentTask = schedulerGetCurrentTask();
                                if(currentTask != NULL){
                                    if(taskToWakeUp->taskPriority < currentTask->taskPriority){
                                        callScheduler = TRUE;
                                    }
                                }
                            }
                        } else {
                            res = SEMAPHORE_ERROR_OPERATION_FAILED; 
                        }
                    } else {
                        res = SEMAPHORE_ERROR_OPERATION_FAILED; 
                    }
                }
            } else{
                if(semaphore->count > 0){
                    semaphore->count--;
                }
                res = SEMAPHORE_OK;
            }
        }else{
            if(semaphore->count > 0){
                semaphore->count--;
            }
            res = SEMAPHORE_OK;
        }
        portableEnableInterrupts();
        if(callScheduler){
            portableCallScheduller();
        }
    }
    return res;
}


/***
 * @brief Gets the current count of the semaphore.
 * @details This function retrieves the current count of the semaphore.
 * @param semaphore Semaphore handler
 * @return Current count of the semaphore
 */
u16 semaphoreGetCount(semaphoreHandler_t semaphore){
    u16 res = 0;
    portableDisableInterrupts();
    if(semaphore != NULL){
        res = semaphore->count;
    }
    portableEnableInterrupts();
    return res;
}


/***
 * @brief Gets the maximum limit of the semaphore.
 * @details This function retrieves the maximum limit of the semaphore.
 * @param semaphore Semaphore handler
 * @return Maximum limit of the semaphore
 */
u16 semaphoreGetLimit(semaphoreHandler_t semaphore){
    u16 res = 0;
    portableDisableInterrupts();
    if(semaphore != NULL){
        res = semaphore->maxCount;
    }
    portableEnableInterrupts();
    return res;
}