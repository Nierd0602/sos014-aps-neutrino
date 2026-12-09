#!/bin/sh
# board_plan.sh - этапы эксперимента на плате Orange Pi PC. ЧЕРНОВИК: проверялась только синтаксисом на Linux.
# Запуск в консоли платы:  cd /tmp; /opt/bin/board_plan.sh <этап>
# Этапы: init | calib | ab | c | de | f
# Параметры можно задать переменными перед запуском, например:  RUNS=3 R=20 /opt/bin/board_plan.sh de
# Захват результатов: включить запись журнала терминала на ноутбуке; CSV печатаются между строками === BEGIN и === END.

BINDIR=/opt/bin
export BINDIR
PRINTCSV=1
export PRINTCSV
cd /tmp

RUNS=${RUNS:-10}      # запусков на режим
CNT=${CNT:-1000}      # слотов на запуск
PER=${PER:-10}        # период, мс
DL=${DL:-5000}        # предел задержки, мкс (подтвердить калибровкой на плате)
WORK=${WORK:-200}     # работа в слоте, мкс
HT=${HT:-4}           # hog в Test (предварительно: по числу ядер)
HS=${HS:-4}           # hog в System
R=${R:-20}            # критический бюджет для серий D/E, мс (подбирается калибровкой)
RF=${RF:-5}           # критический бюджет для серии F (банкротство), мс (подбирается калибровкой)

start_hogs() {  # $1 секунд, $2 число в Test, $3 число в System
    n=0
    while [ $n -lt $2 ]; do
        on -Xaps=Test $BINDIR/hog $1 &
        n=$(( n + 1 ))
    done
    n=0
    while [ $n -lt $3 ]; do
        $BINDIR/hog $1 &
        n=$(( n + 1 ))
    done
}

case "$1" in
init)
    aps create -b 50 -B 5 Test
    aps show
    uname -a
    pidin info
    $BINDIR/tickinfo
    ;;
calib)
    # Проверка точности учёта долей CPU при известной нагрузке (как опыты 2 и 3 из ППЭ).
    for b in 50 20 5; do
        aps modify -b $b Test
        echo "=== calib: бюджет Test $b %, hog Test/System = $HT/$HS"
        start_hogs 14 $HT $HS
        sleep 8
        aps show
        wait
    done
    ;;
ab)
    aps modify -b 50 Test
    $BINDIR/run_series.sh AB "normal critical" $RUNS $CNT $PER $DL 20 $WORK 0 0 0
    ;;
c)
    aps modify -b 50 Test
    $BINDIR/run_series.sh C "normal critical" $RUNS $CNT $PER $DL 20 $WORK 0 $HS 0
    ;;
de)
    aps modify -b 5 Test
    aps modify -B $R Test
    aps show
    $BINDIR/run_series.sh DE "normal critical" $RUNS $CNT $PER $DL 20 $WORK $HT $HS 0
    ;;
f)
    aps modify -b 5 Test
    aps modify -B $RF Test
    aps show
    CRITOBS_TRACE=/tmp/trace_F.csv
    export CRITOBS_TRACE
    $BINDIR/run_series.sh F "normal critical" $RUNS $CNT $PER $DL 20 $WORK $HT $HS 0
    unset CRITOBS_TRACE
    echo "=== BEGIN trace_F.csv"
    cat /tmp/trace_F.csv
    echo "=== END trace_F.csv"
    ;;
*)
    echo "Использование: $0 init|calib|ab|c|de|f"
    exit 1
    ;;
esac
