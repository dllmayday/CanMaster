#ifndef CANMASTER_MODEL_SIGNALPACK_H
#define CANMASTER_MODEL_SIGNALPACK_H

#include <QByteArray>
#include <QHash>
#include <QString>

#include "dbc/DbcTypes.h"

/*!
 * \file SignalPack.h
 * \brief DBC 信号 → 报文字节的拼接（编码）与位域读取
 *
 * 位序约定与 DBC 标准一致，也和 As_dbc 的解码路径保持互逆：
 *  - Intel（@1）：startBit 为最低位，位号在"字节内 LSB=0"的线性编号上递增；
 *  - Motorola（@0）：startBit 为最高位，按锯齿顺序逐位前进
 *    （字节内 7→0，跨字节后从下一字节 bit7 继续）。
 * 这是 SavvyCAN DBC 编辑器采用的同一套游标推进方式，端口过来可保证
 * "界面填物理值 → 打包成字节 → 解码回来数值一致"。
 */
namespace sigpack {

/// 物理值 → 原始值（未取整）；factor=0 时按 1 处理
double rawFromPhysical(const as::dbc::Signal &signal, double physical);

/// 原始值 → 物理值
double physicalFromRaw(const as::dbc::Signal &signal, double raw);

/// 值表描述；未命中返回空串
QString describeRaw(const as::dbc::Signal &signal, quint64 raw);

/// 把原始值按位写入 data（data 长度须覆盖信号位域）
bool setBits(QByteArray &data, const as::dbc::Signal &signal, quint64 raw);

/// 从 data 读出信号原始值（内含符号扩展 / float 重解释前的基础位提取）
bool getBits(const QByteArray &data, const as::dbc::Signal &signal, quint64 *rawOut);

/// 物理值写位域；outOfRange 返回是否因超出位宽而做了截断
bool setPhysical(QByteArray &data, const as::dbc::Signal &signal, double physical,
                 bool *outOfRange = nullptr);

/// 原始值对应的物理值（含 float / 有符号处理）
double rawToPhysical(const as::dbc::Signal &signal, quint64 raw);

/// 读出信号当前物理值（data 长度不足或位域非法时返回 false）
bool readPhysical(const QByteArray &data, const as::dbc::Signal &signal, double *physical);

/*!
 * \brief 按一组"信号名 → 物理值"拼出整帧数据
 *
 * 长度取 msg.dlc（CAN FD 上限 64，经典 CAN 8）。未提供的信号保持初值 0；
 * 多路复用：若提供了选择子信号，只拼接与选择值匹配的子信号。
 */
QByteArray buildPayload(const as::dbc::Message &msg, const QHash<QString, double> &physicalValues);

} // namespace sigpack

#endif // CANMASTER_MODEL_SIGNALPACK_H
