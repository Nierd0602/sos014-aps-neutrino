#!/bin/sh
# run_series.sh (редакция 2) - серия запусков наблюдателя под фоновой нагрузкой.
# Не требует sed и tee (для минимального образа платы). Проверялась только на Linux с заглушками.
# Использование:
#   ./run_series.sh <метка> "<режимы>" <число_запусков> [count] [period_ms] [deadline_us] [prio] [work_us] [hogs_test] [hogs_system] [hog_prio]
# Пример: серия E, режимы поочерёдно, 10 запусков:
#   ./run_series.sh E "normal critical" 10 1000 10 5000 20 200 2 2 0
# Переменные окружения:
#   BINDIR     каталог с critobs и hog (по умолчанию текущий; на плате /opt/bin)
#   HOGDUR     длительность работы hog, с (по умолчанию период*count/1000 + 8)
#   PRINTCSV=1 в конце вывести res_<метка>.csv в консоль (для захвата журнала терминала на плате)
# Предусловия: партиция Test уже создана командой aps create.
# Результат: res_<метка>.csv (одна строка на запуск) и log_<метка>.txt (aps show до и после каждого запуска).

LABEL=$1
MODES=$2
RUNS=$3
if [ -z "$LABEL" ] || [ -z "$MODES" ] || [ -z "$RUNS" ]; then
    echo "Использование: $0 <метка> \"<режимы>\" <запуски> [count period_ms deadline_us prio work_us hogs_test hogs_system hog_prio]"
    exit 1
fi
COUNT=${4:-1000}
PERIOD=${5:-10}
DEADLINE=${6:-5000}
PRIO=${7:-20}
WORK=${8:-200}
HT=${9:-2}
HS=${10:-2}
HP=${11:-0}
BIN=${BINDIR:-.}
OUT=res_$LABEL.csv
LOG=log_$LABEL.txt
DUR=$(( COUNT * PERIOD / 1000 + 8 ))
HOGDUR=${HOGDUR:-$DUR}

MSG="Серия $LABEL: режимы '$MODES', запусков $RUNS, count=$COUNT, period=$PERIOD мс, deadline=$DEADLINE мкс, work=$WORK мкс, hog Test/System=$HT/$HS"
echo "$MSG"
echo "$MSG" >> $LOG
aps show >> $LOG

i=1
while [ $i -le $RUNS ]; do
    for m in $MODES; do
        n=0
        while [ $n -lt $HT ]; do
            on -Xaps=Test $BIN/hog $HOGDUR $HP &
            n=$(( n + 1 ))
        done
        n=0
        while [ $n -lt $HS ]; do
            $BIN/hog $HOGDUR $HP &
            n=$(( n + 1 ))
        done
        sleep 2
        echo "=== запуск $i, режим $m, $(date)" >> $LOG
        aps show >> $LOG
        on -Xaps=Test $BIN/critobs $m $PERIOD $DEADLINE $COUNT $PRIO $WORK > tmp_out.txt 2>> $LOG
        rc=$?
        cat tmp_out.txt >> $LOG
        aps show >> $LOG
        line=$(grep '^CSV,' tmp_out.txt)
        if [ -n "$line" ]; then
            echo "$LABEL,$i,${line#CSV,}" >> $OUT
            echo "запуск $i режим $m: $(grep on_time tmp_out.txt)"
        else
            echo "запуск $i режим $m: НЕУДАЧА rc=$rc (см. $LOG)"
        fi
        wait
    done
    i=$(( i + 1 ))
done
echo "Готово: $OUT"
if [ -n "$PRINTCSV" ]; then
    echo "=== BEGIN $OUT"
    cat $OUT
    echo "=== END $OUT"
fi
