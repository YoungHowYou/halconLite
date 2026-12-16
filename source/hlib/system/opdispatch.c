/*****************************************************************************
 * opdispatch.c -- operator dispatch core (halcon.dll)
 *****************************************************************************
 *
 * Recovered from CCallHProc @0x180750c40:
 *
 *   opid  = proc->[+0x18]                      (movsxd rbp,[rdi+0x18])
 *   entry = g_dispatch + opid*16               (shl r13,4 / mov rbx,[g])
 *   [entry+8] == -1  -> the operator is skipped
 *   [entry+8] ==  0  -> error 0x235f, operator reported as not available
 *   otherwise        -> call qword ptr [entry]  (0x180750e2d)
 *
 * So a dispatch entry is 16 bytes: the operator function at +0x00 and a status
 * word at +0x08. The 0x130 byte operator records (name at +0x10) hold the
 * metadata used by the introspection operators.
 *
 * HalconLite starts with the dispatch table empty except for the introspection
 * operators implemented here; every other entry reports 0x235f exactly like
 * the shipped runtime does for an operator that is present but unavailable.
 * The surrounding framework of the original (FP environment capture, parallel
 * execution, timing) has no behavioural effect on a single call and is not
 * reproduced yet.
 *
 *****************************************************************************/

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <intrin.h>

#include "Halcon.h"
#include "hlib/HInstance.h"

#include "hproc_internal.h"
#include "objparam.h"
#include "operator_table.h"
#include "operator_info.h"
#include "operator_names.h"
#include "operator_docs.h"
#include "operator_params.h"
#include "operator_defaults.h"
#include "operator_chapters.h"
#include "operator_values.h"
#include "operator_cname.h"
#include "opdispatch.h"
#include "../graphics/window_thread.h"
#include "tuple_op.h"
#include "regexp.h"

#define HERRLITE_OP_UNAVAILABLE 9055 /* 0x235f: entry status is 0        */
#define HERRLITE_OP_COUNT       8192 /* capacity: 2312 shipped + package slots */
#define HTS_ERR_WRONG_TYPE       1201 /* wrong type of a control parameter */
#define HTS_ERR_WRONG_NUM_VALUES 1401 /* wrong number of control values    */
#define HTS_ERR_UNKNOWN_OPERATOR 8000 /* unknown operator name             */
#define HTS_ERR_WRONG_CTRL_PAR_INFO 1302 /* wrong value of a control parameter */
#define HTS_ERR_WRONG_PARAM_NAME 5226 /* wrong parameter name for the operator */
#define HTS_ERR_WRONG_CTRL_PAR_3 1303 /* wrong value of control parameter 3 */

typedef void (*HOpFunc)(Hproc_handle);

/* Operator bodies implemented outside this file. */
extern void HtsOpNotImplemented(Hproc_handle proc_handle);
extern void HtsOpAutoThreshold(Hproc_handle proc_handle);
extern void HtsOpBinThreshold(Hproc_handle proc_handle);
extern void HtsOpHistoToThresh(Hproc_handle proc_handle);
extern void HtsRegisterTupleOperators(void);
extern void HtsOpTupleGenSequence(Hproc_handle proc_handle);
static void HtsOpTimeInvoke(Hproc_handle proc, int opid,
                            void (*fn)(Hproc_handle));

/* window state layer (hlib/graphics) */
extern void HtsOpSetWindowType(Hproc_handle proc_handle);
extern void HtsOpGetWindowAttr(Hproc_handle proc_handle);
extern void HtsOpSetWindowAttr(Hproc_handle proc_handle);
extern void HtsOpQueryShape(Hproc_handle proc_handle);
extern void HtsOpQueryLut(Hproc_handle proc_handle);
extern void HtsOpQueryColor(Hproc_handle proc_handle);
extern void HtsOpGetRgb(Hproc_handle proc_handle);
extern void HtsOpSetRgb(Hproc_handle proc_handle);
extern void HtsOpSetCheck(Hproc_handle proc_handle);
extern void HtsOpTupleConstant(Hproc_handle proc_handle);
extern void HtsOpOpenWindow(Hproc_handle proc_handle);
extern void HtsOpCloseWindow(Hproc_handle proc_handle);
extern void HtsOpClearWindow(Hproc_handle proc_handle);
extern void HtsOpGetWindowExtents(Hproc_handle proc_handle);
extern void HtsOpSetWindowExtents(Hproc_handle proc_handle);
extern void HtsOpSetPart(Hproc_handle proc_handle);
extern void HtsOpGetPart(Hproc_handle proc_handle);
extern void HtsOpConvertCoordinatesImageToWindow(Hproc_handle proc_handle);
extern void HtsOpConvertCoordinatesWindowToImage(Hproc_handle proc_handle);
extern void HtsOpGetTposition(Hproc_handle proc_handle);
extern void HtsOpGetMposition(Hproc_handle proc_handle);
extern void HtsOpGetMbutton(Hproc_handle proc_handle);
extern void HtsOpSendMouseDownEvent(Hproc_handle proc_handle);
extern void HtsOpSendMouseUpEvent(Hproc_handle proc_handle);
extern void HtsOpSendMouseDragEvent(Hproc_handle proc_handle);
extern void HtsOpSendMouseDoubleClickEvent(Hproc_handle proc_handle);
extern void HtsOpDrawRectangle1(Hproc_handle proc_handle);
extern void HtsOpDrawLine(Hproc_handle proc_handle);
extern void HtsOpDrawPoint(Hproc_handle proc_handle);
extern void HtsOpGetShape(Hproc_handle proc_handle);
extern void HtsOpGetPaint(Hproc_handle proc_handle);
extern void HtsOpGetDraw(Hproc_handle proc_handle);
extern void HtsOpGetLineWidth(Hproc_handle proc_handle);
extern void HtsOpGetLineApprox(Hproc_handle proc_handle);
extern void HtsOpGetLineStyle(Hproc_handle proc_handle);
extern void HtsOpGetLut(Hproc_handle proc_handle);
extern void HtsOpGetContourStyle(Hproc_handle proc_handle);
extern void HtsOpSetColor(Hproc_handle proc_handle);
extern void HtsOpSetColored(Hproc_handle proc_handle);
extern void HtsOpSetDraw(Hproc_handle proc_handle);
extern void HtsOpSetLineWidth(Hproc_handle proc_handle);
extern void HtsOpSetLineApprox(Hproc_handle proc_handle);
extern void HtsOpSetLineStyle(Hproc_handle proc_handle);
extern void HtsOpSetPaint(Hproc_handle proc_handle);
extern void HtsOpSetShape(Hproc_handle proc_handle);
extern void HtsOpSetLut(Hproc_handle proc_handle);
extern void HtsOpSetContourStyle(Hproc_handle proc_handle);
extern void HtsOpGetWindowParam(Hproc_handle proc_handle);
extern void HtsOpSetWindowParam(Hproc_handle proc_handle);
extern void HtsOpSetContentUpdateCallback(Hproc_handle proc_handle);
extern void HtsOpQueryWindowType(Hproc_handle proc_handle);
extern void HtsOpGetWindowType(Hproc_handle proc_handle);
extern void HtsOpQueryFont(Hproc_handle proc_handle);
extern void HtsOpSetFont(Hproc_handle proc_handle);
extern void HtsOpGetFont(Hproc_handle proc_handle);
extern void HtsOpGetFontExtents(Hproc_handle proc_handle);
extern void HtsOpGetStringExtents(Hproc_handle proc_handle);
extern void HtsOpSetTposition(Hproc_handle proc_handle);
extern void HtsOpWriteString(Hproc_handle proc_handle);
extern void HtsOpDispObj(Hproc_handle proc_handle);
extern void HtsOpDispRegion(Hproc_handle proc_handle);
extern void HtsOpDispLine(Hproc_handle proc_handle);
extern void HtsOpDispCircle(Hproc_handle proc_handle);
extern void HtsOpDispCross(Hproc_handle proc_handle);
extern void HtsOpDispArrow(Hproc_handle proc_handle);
extern void HtsOpDispRectangle1(Hproc_handle proc_handle);
extern void HtsOpDispImage(Hproc_handle proc_handle);
extern void HtsOpDispXld(Hproc_handle proc_handle);
extern void HtsOpDispText(Hproc_handle proc_handle);
extern void HtsOpDumpWindowImage(Hproc_handle proc_handle);
extern void HtsOpThreshold(Hproc_handle proc_handle);
extern void HtsOpCountObj(Hproc_handle proc_handle);
extern void HtsOpGetObjClass(Hproc_handle proc_handle);
extern void HtsOpObjToInteger(Hproc_handle proc_handle);
extern void HtsOpGetWindowPointer3(Hproc_handle proc_handle);
extern void HtsOpTestRegionPoint(Hproc_handle proc_handle);
extern void HtsOpAccessChannel(Hproc_handle proc_handle);
extern void HtsOpSmallestRectangle1Xld(Hproc_handle proc_handle);
extern void HtsOpConcatObj(Hproc_handle proc_handle);
extern void HtsOpCopyObj(Hproc_handle proc_handle);
extern void HtsOpClearObj(Hproc_handle proc_handle);
extern void HtsOpGetRegionRuns(Hproc_handle proc_handle);
extern void HtsOpGetRegionPoints(Hproc_handle proc_handle);
extern void HtsOpCreateEvent(Hproc_handle proc_handle);
extern void HtsOpSignalEvent(Hproc_handle proc_handle);
extern void HtsOpWaitEvent(Hproc_handle proc_handle);
extern void HtsOpTryWaitEvent(Hproc_handle proc_handle);
extern void HtsOpClearEvent(Hproc_handle proc_handle);
extern void HtsOpCreateMutex(Hproc_handle proc_handle);
extern void HtsOpLockMutex(Hproc_handle proc_handle);
extern void HtsOpTryLockMutex(Hproc_handle proc_handle);
extern void HtsOpUnlockMutex(Hproc_handle proc_handle);
extern void HtsOpClearMutex(Hproc_handle proc_handle);
extern void HtsOpGetImagePointer1(Hproc_handle proc_handle);
extern void HtsOpGetImagePointer3(Hproc_handle proc_handle);
extern void HtsOpGenImageConst(Hproc_handle proc_handle);
extern void HtsOpGenImage1(Hproc_handle proc_handle);
extern void HtsOpGenImage3(Hproc_handle proc_handle);
extern void HtsOpGetSystem(Hproc_handle proc_handle);
extern void HtsOpSetSystem(Hproc_handle proc_handle);
extern void HtsOpGetSystemInfo(Hproc_handle proc_handle);
extern void HtsOpResetObjDb(Hproc_handle proc_handle);
extern void HtsOpCountSeconds(Hproc_handle proc_handle);
extern void HtsOpGetErrorText(Hproc_handle proc_handle);
extern void HtsOpGetCurrentHthreadId(Hproc_handle proc_handle);
extern void HtsOpGetKeywords(Hproc_handle proc_handle);

/* container domain: dict and generic handle operators (hlib/container) */
extern void HtsOpCreateDict(Hproc_handle proc_handle);
extern void HtsOpSetDictTuple(Hproc_handle proc_handle);
extern void HtsOpGetDictTuple(Hproc_handle proc_handle);
extern void HtsOpRemoveDictKey(Hproc_handle proc_handle);
extern void HtsOpSetDictTupleAt(Hproc_handle proc_handle);
extern void HtsOpCopyDict(Hproc_handle proc_handle);
extern void HtsOpGetDictParam(Hproc_handle proc_handle);
extern void HtsOpDictToJson(Hproc_handle proc_handle);
extern void HtsOpJsonToDict(Hproc_handle proc_handle);
extern void HtsOpReadDict(Hproc_handle proc_handle);
extern void HtsOpWriteDict(Hproc_handle proc_handle);
extern void HtsOpGetDictObject(Hproc_handle proc_handle);
extern void HtsOpSetDictObject(Hproc_handle proc_handle);
extern void HtsOpClearHandle(Hproc_handle proc_handle);
extern void HtsOpHandleToInteger(Hproc_handle proc_handle);
extern void HtsOpIntegerToHandle(Hproc_handle proc_handle);
extern void HtsOpTupleIsValidHandle(Hproc_handle proc_handle);
extern void HtsOpSerializeHandle(Hproc_handle proc_handle);
extern void HtsOpDeserializeHandle(Hproc_handle proc_handle);
extern void HtsOpGetHandleParam(Hproc_handle proc_handle);
extern void HtsOpGetHandleTuple(Hproc_handle proc_handle);
extern void HtsOpGetHandleObject(Hproc_handle proc_handle);

/* container domain: message and message queue (hlib/container) */
extern void HtsOpCreateMessage(Hproc_handle proc_handle);
extern void HtsOpClearMessage(Hproc_handle proc_handle);
extern void HtsOpSetMessageTuple(Hproc_handle proc_handle);
extern void HtsOpGetMessageTuple(Hproc_handle proc_handle);
extern void HtsOpGetMessageParam(Hproc_handle proc_handle);
extern void HtsOpSetMessageParam(Hproc_handle proc_handle);
extern void HtsOpGetMessageObj(Hproc_handle proc_handle);
extern void HtsOpSetMessageObj(Hproc_handle proc_handle);
extern void HtsOpReadMessage(Hproc_handle proc_handle);
extern void HtsOpWriteMessage(Hproc_handle proc_handle);
extern void HtsOpCreateMessageQueue(Hproc_handle proc_handle);
extern void HtsOpClearMessageQueue(Hproc_handle proc_handle);
extern void HtsOpEnqueueMessage(Hproc_handle proc_handle);
extern void HtsOpDequeueMessage(Hproc_handle proc_handle);
extern void HtsOpGetMessageQueueParam(Hproc_handle proc_handle);
extern void HtsOpSetMessageQueueParam(Hproc_handle proc_handle);

/* P4.2 image access (hlib/image/imgops.c) */
extern void HtsOpGetImageSize(Hproc_handle proc_handle);
extern void HtsOpCopyImage(Hproc_handle proc_handle);
extern void HtsOpGetGrayval(Hproc_handle proc_handle);
extern void HtsOpReadImage(Hproc_handle proc_handle);
extern void HtsOpCreateDataCode2DModel(Hproc_handle proc_handle);
extern void HtsOpFindDataCode2D(Hproc_handle proc_handle);
extern void HtsOpClearDataCode2DModel(Hproc_handle proc_handle);
extern void HtsOpCreateMetrologyModel(Hproc_handle proc_handle);
extern void HtsOpSetMetrologyModelImageSize(Hproc_handle proc_handle);
extern void HtsOpAddMetrologyObjectCircleMeasure(Hproc_handle proc_handle);
extern void HtsOpApplyMetrologyModel(Hproc_handle proc_handle);
extern void HtsOpGetMetrologyObjectResult(Hproc_handle proc_handle);
extern void HtsOpGetMetrologyObjectMeasures(Hproc_handle proc_handle);
extern void HtsOpClearMetrologyModel(Hproc_handle proc_handle);
extern void HtsOpGenCircleContourXld(Hproc_handle proc_handle);
extern void HtsOpOpenFramegrabber(Hproc_handle proc_handle);
extern void HtsOpGrabImage(Hproc_handle proc_handle);
extern void HtsOpCloseFramegrabber(Hproc_handle proc_handle);
extern void HtsOpWriteImage(Hproc_handle proc_handle);
extern void HtsOpGetImageType(Hproc_handle proc_handle);
extern void HtsOpGetDomain(Hproc_handle proc_handle);
extern void HtsOpChangeDomain(Hproc_handle proc_handle);
extern void HtsOpOverpaintRegion(Hproc_handle proc_handle);
extern void HtsOpMedianImage(Hproc_handle proc_handle);
extern void HtsOpReduceDomain(Hproc_handle proc_handle);
extern void HtsOpClipRegion(Hproc_handle proc_handle);
extern void HtsOpGenRegionPoints(Hproc_handle proc_handle);
extern void HtsOpGenRegionLine(Hproc_handle proc_handle);
extern void HtsOpGenRegionPolygonFilled(Hproc_handle proc_handle);
extern void HtsOpSmallestRectangle2(Hproc_handle proc_handle);
extern void HtsOpSelectShapeStd(Hproc_handle proc_handle);
extern void HtsOpMoveRegion(Hproc_handle proc_handle);
extern void HtsOpSelectObj(Hproc_handle proc_handle);
extern void HtsOpCompareObj(Hproc_handle proc_handle);
extern void HtsOpInsertObj(Hproc_handle proc_handle);
extern void HtsOpRemoveObj(Hproc_handle proc_handle);
extern void HtsOpReplaceObj(Hproc_handle proc_handle);
extern void HtsOpGenEmptyRegion(Hproc_handle proc_handle);
extern void HtsOpGenEmptyObj(Hproc_handle proc_handle);
extern void HtsOpCompose3(Hproc_handle proc_handle);
extern void HtsOpDecompose3(Hproc_handle proc_handle);
extern void HtsOpWaitSeconds(Hproc_handle proc_handle);
extern void HtsOpGenCircle(Hproc_handle proc_handle);
extern void HtsOpGenRectangle2(Hproc_handle proc_handle);
extern void HtsOpScaleImage(Hproc_handle proc_handle);
extern void HtsOpFileExists(Hproc_handle proc_handle);
extern void HtsOpOpenFile(Hproc_handle proc_handle);
extern void HtsOpCloseFile(Hproc_handle proc_handle);
extern void HtsOpFWriteString(Hproc_handle proc_handle);
extern void HtsOpFReadLine(Hproc_handle proc_handle);
extern void HtsOpFReadString(Hproc_handle proc_handle);
extern void HtsOpListFiles(Hproc_handle proc_handle);
extern void HtsOpDeleteFile(Hproc_handle proc_handle);
extern void HtsOpCopyFile(Hproc_handle proc_handle);
extern void HtsOpMakeDir(Hproc_handle proc_handle);
extern void HtsOpRemoveDir(Hproc_handle proc_handle);
extern void HtsOpFReadChar(Hproc_handle proc_handle);
extern void HtsOpFNewLine(Hproc_handle proc_handle);
extern void HtsOpIntersection(Hproc_handle proc_handle);
extern void HtsOpDifference(Hproc_handle proc_handle);
extern void HtsOpFillUp(Hproc_handle proc_handle);
extern void HtsOpBinaryThreshold(Hproc_handle proc_handle);
extern void HtsOpCharThreshold(Hproc_handle proc_handle);
extern void HtsOpIntensity(Hproc_handle proc_handle);
extern void HtsOpRegionFeatures(Hproc_handle proc_handle);
extern void HtsOpMirrorRegion(Hproc_handle proc_handle);
extern void HtsOpTransposeRegion(Hproc_handle proc_handle);
extern void HtsOpZoomRegion(Hproc_handle proc_handle);
extern void HtsOpGenCheckerRegion(Hproc_handle proc_handle);
extern void HtsOpGetImageTime(Hproc_handle proc_handle);
extern void HtsOpFillUpShape(Hproc_handle proc_handle);
extern void HtsOpHammingDistance(Hproc_handle proc_handle);
extern void HtsOpExpandRegion(Hproc_handle proc_handle);
extern void HtsOpSelectShapeProto(Hproc_handle proc_handle);
extern void HtsOpHammingDistanceNorm(Hproc_handle proc_handle);
extern void HtsOpGrayProjections(Hproc_handle proc_handle);
extern void HtsOpGrayHistoAbs(Hproc_handle proc_handle);
/* HtsOpGrayHisto lives in regionops.c */
extern void HtsOpGenEllipse(Hproc_handle proc_handle);
extern void HtsOpAffineTransRegion(Hproc_handle proc_handle);
extern void HtsOpGrayOpeningRect(Hproc_handle proc_handle);
extern void HtsOpGrayClosingRect(Hproc_handle proc_handle);
extern void HtsOpGrayOpening(Hproc_handle proc_handle);
extern void HtsOpGrayClosing(Hproc_handle proc_handle);
extern void HtsOpGrayOpeningShape(Hproc_handle proc_handle);
extern void HtsOpPaintRegion(Hproc_handle proc_handle);
extern void HtsOpGrayClosingShape(Hproc_handle proc_handle);
extern void HtsOpGrayClosingRect(Hproc_handle proc_handle);
extern void HtsOpShapeTrans(Hproc_handle proc_handle);
extern void HtsOpBoundary(Hproc_handle proc_handle);
extern void HtsOpTopHat(Hproc_handle proc_handle);
extern void HtsOpBottomHat(Hproc_handle proc_handle);
extern void HtsOpHitOrMiss(Hproc_handle proc_handle);
extern void HtsOpMinkowskiAdd1(Hproc_handle proc_handle);
extern void HtsOpMinkowskiSub1(Hproc_handle proc_handle);
extern void HtsOpMinkowskiAdd2(Hproc_handle proc_handle);
extern void HtsOpMinkowskiSub2(Hproc_handle proc_handle);
extern void HtsOpEllipticAxis(Hproc_handle proc_handle);
extern void HtsOpMomentsRegion2nd(Hproc_handle proc_handle);
extern void HtsOpMomentsRegion2ndInvar(Hproc_handle proc_handle);
extern void HtsOpMomentsRegion2ndRelInvar(Hproc_handle proc_handle);
extern void HtsOpMomentsRegion3rd(Hproc_handle proc_handle);
extern void HtsOpMomentsRegion3rdInvar(Hproc_handle proc_handle);
extern void HtsOpMomentsRegionCentral(Hproc_handle proc_handle);
extern void HtsOpMomentsRegionCentralInvar(Hproc_handle proc_handle);
extern void HtsOpEccentricity(Hproc_handle proc_handle);
extern void HtsOpOrientationRegion(Hproc_handle proc_handle);
extern void HtsOpHeightWidthRatio(Hproc_handle proc_handle);
extern void HtsOpDiameterRegion(Hproc_handle proc_handle);
extern void HtsOpCircularity(Hproc_handle proc_handle);
extern void HtsOpContlength(Hproc_handle proc_handle);
extern void HtsOpCompactness(Hproc_handle proc_handle);
extern void HtsOpConvexity(Hproc_handle proc_handle);
extern void HtsOpRectangularity(Hproc_handle proc_handle);
extern void HtsOpSmallestCircle(Hproc_handle proc_handle);
extern void HtsOpInnerRectangle1(Hproc_handle proc_handle);
extern void HtsOpConnectAndHoles(Hproc_handle proc_handle);
extern void HtsOpAreaHoles(Hproc_handle proc_handle);
extern void HtsOpEulerNumber(Hproc_handle proc_handle);
extern void HtsOpInnerCircle(Hproc_handle proc_handle);
extern void HtsOpRoundness(Hproc_handle proc_handle);
extern void HtsOpOrientationXld(Hproc_handle proc_handle);
extern void HtsOpSmallestCircleXld(Hproc_handle proc_handle);
extern void HtsOpAreaCenterPointsXld(Hproc_handle proc_handle);
extern void HtsOpMomentsPointsXld(Hproc_handle proc_handle);
extern void HtsOpEllipticAxisPointsXld(Hproc_handle proc_handle);
extern void HtsOpOrientationPointsXld(Hproc_handle proc_handle);
extern void HtsOpEccentricityPointsXld(Hproc_handle proc_handle);
extern void HtsOpMomentsXld(Hproc_handle proc_handle);
extern void HtsOpEllipticAxisXld(Hproc_handle proc_handle);
extern void HtsOpEccentricityXld(Hproc_handle proc_handle);
extern void HtsOpHeightWidthRatioXld(Hproc_handle proc_handle);
extern void HtsOpCompactnessXld(Hproc_handle proc_handle);
extern void HtsOpCircularityXld(Hproc_handle proc_handle);
extern void HtsOpConvexityXld(Hproc_handle proc_handle);
extern void HtsOpRectangularityXld(Hproc_handle proc_handle);
extern void HtsOpDiameterXld(Hproc_handle proc_handle);
extern void HtsOpSmallestRectangle2XldTuple(Hproc_handle proc_handle);
extern void HtsOpVectorAngleToRigid(Hproc_handle proc_handle);
extern void HtsOpVectorToRigid(Hproc_handle proc_handle);
extern void HtsOpCreateShapeModel(Hproc_handle proc_handle);
extern void HtsOpCreateScaledShapeModel(Hproc_handle proc_handle);
extern void HtsOpFindShapeModel(Hproc_handle proc_handle);
extern void HtsOpFindScaledShapeModel(Hproc_handle proc_handle);
extern void HtsOpClearShapeModel(Hproc_handle proc_handle);
extern void HtsOpGetShapeModelContours(Hproc_handle proc_handle);
extern void HtsOpHomMat3dTranspose(Hproc_handle proc_handle);
extern void HtsOpHomMat3dDeterminant(Hproc_handle proc_handle);
extern void HtsOpGrayFeatures(Hproc_handle proc_handle);
extern void HtsOpSelectGray(Hproc_handle proc_handle);
extern void HtsOpMinMaxGray(Hproc_handle proc_handle);
extern void HtsOpGrayHistoRange(Hproc_handle proc_handle);
extern void HtsOpGrayHisto(Hproc_handle proc_handle);
extern void HtsOpMomentsGrayPlane(Hproc_handle proc_handle);
extern void HtsOpEllipticAxisGray(Hproc_handle proc_handle);
extern void HtsOpAreaCenterGray(Hproc_handle proc_handle);
extern void HtsOpSmallestRectangle1(Hproc_handle proc_handle);
extern void HtsOpSubImage(Hproc_handle proc_handle);
extern void HtsOpAddImage(Hproc_handle proc_handle);
extern void HtsOpMultImage(Hproc_handle proc_handle);
extern void HtsOpDivImage(Hproc_handle proc_handle);
extern void HtsOpAbsImage(Hproc_handle proc_handle);
extern void HtsOpSqrtImage(Hproc_handle proc_handle);
extern void HtsOpInvertImage(Hproc_handle proc_handle);
extern void HtsOpGenImageProto(Hproc_handle proc_handle);
extern void HtsOpSobelAmp(Hproc_handle proc_handle);
extern void HtsOpTileImages(Hproc_handle proc_handle);
extern void HtsOpConvertImageType(Hproc_handle proc_handle);
extern void HtsOpCropRectangle1(Hproc_handle proc_handle);
extern void HtsOpCropPart(Hproc_handle proc_handle);
extern void HtsOpRotateImage(Hproc_handle proc_handle);
extern void HtsOpMirrorImage(Hproc_handle proc_handle);
extern void HtsOpFullDomain(Hproc_handle proc_handle);
extern void HtsOpDynThreshold(Hproc_handle proc_handle);
extern void HtsOpHysteresisThreshold(Hproc_handle proc_handle);
extern void HtsOpVarThreshold(Hproc_handle proc_handle);
extern void HtsOpExpandLine(Hproc_handle proc_handle);
extern void HtsOpRegionGrowing(Hproc_handle proc_handle);
extern void HtsOpDualThreshold(Hproc_handle proc_handle);
extern void HtsOpVarThreshold(Hproc_handle proc_handle);
extern void HtsOpZeroCrossing(Hproc_handle proc_handle);
extern void HtsOpLocalMin(Hproc_handle proc_handle);
extern void HtsOpLocalMax(Hproc_handle proc_handle);
extern void HtsOpPlateaus(Hproc_handle proc_handle);
extern void HtsOpPlateausCenter(Hproc_handle proc_handle);
extern void HtsOpLowlands(Hproc_handle proc_handle);
extern void HtsOpLowlandsCenter(Hproc_handle proc_handle);
extern void HtsOpRgb1ToGray(Hproc_handle proc_handle);
extern void HtsOpMeanImage(Hproc_handle proc_handle);
extern void HtsOpEmphasize(Hproc_handle proc_handle);
extern void HtsOpSortRegion(Hproc_handle proc_handle);
/* XLD: source/hlib/xld/xld.c */
extern void HtsOpGenCrossContourXld(Hproc_handle proc_handle);
extern void HtsOpGetContourXld(Hproc_handle proc_handle);
extern void HtsOpSmallestRectangle2Xld(Hproc_handle proc_handle);
extern void HtsOpGenContourPolygonXld(Hproc_handle proc_handle);
extern void HtsOpCropContoursXld(Hproc_handle proc_handle);
extern void HtsOpLengthXld(Hproc_handle proc_handle);
extern void HtsOpGenRegionContourXld(Hproc_handle proc_handle);
extern void HtsOpThresholdSubPix(Hproc_handle proc_handle);
extern void HtsOpUnionCollinearContoursXld(Hproc_handle proc_handle);
extern void HtsOpUnion2(Hproc_handle proc_handle);
extern void HtsOpUnion1(Hproc_handle proc_handle);
extern void HtsOpComplement(Hproc_handle proc_handle);
extern void HtsOpDilationCircle(Hproc_handle proc_handle);
extern void HtsOpErosionCircle(Hproc_handle proc_handle);
extern void HtsOpOpeningCircle(Hproc_handle proc_handle);
extern void HtsOpClosingCircle(Hproc_handle proc_handle);
extern void HtsOpDilationRectangle1(Hproc_handle proc_handle);
extern void HtsOpErosionRectangle1(Hproc_handle proc_handle);
extern void HtsOpOpeningRectangle1(Hproc_handle proc_handle);
extern void HtsOpClosingRectangle1(Hproc_handle proc_handle);
extern void HtsOpDilation1(Hproc_handle proc_handle);
extern void HtsOpErosion1(Hproc_handle proc_handle);
extern void HtsOpDilation2(Hproc_handle proc_handle);
extern void HtsOpErosion2(Hproc_handle proc_handle);
extern void HtsOpOpening(Hproc_handle proc_handle);
extern void HtsOpClosing(Hproc_handle proc_handle);
extern void HtsOpCountChannels(Hproc_handle proc_handle);
extern void HtsOpSetGrayval(Hproc_handle proc_handle);

/* P4.2/P4.4 region base and shape selection (hlib/region/regionops.c) */
extern void HtsOpGenRectangle1(Hproc_handle proc_handle);
extern void HtsOpConnection(Hproc_handle proc_handle);
extern void HtsOpAreaCenter(Hproc_handle proc_handle);
extern void HtsOpGenRegionRuns(Hproc_handle proc_handle);
extern void HtsOpSelectShape(Hproc_handle proc_handle);

/* P4.4 geometric measurement (hlib/mathematics/geommeasure.c) */
extern void HtsOpDistancePp(Hproc_handle proc_handle);
extern void HtsOpAngleLx(Hproc_handle proc_handle);

/* P4.5 homogeneous matrices (hlib/mathematics/hommat.c) */
extern void HtsOpCreatePose(Hproc_handle proc_handle);
extern void HtsOpPoseToHomMat3D(Hproc_handle proc_handle);
extern void HtsOpPoseInvert(Hproc_handle proc_handle);
extern void HtsOpAffineTransPoint3D(Hproc_handle proc_handle);
extern void HtsOpHomMat3dIdentity(Hproc_handle proc_handle);
extern void HtsOpHomMat3dTranslate(Hproc_handle proc_handle);
extern void HtsOpHomMat3dTranslateLocal(Hproc_handle proc_handle);
extern void HtsOpHomMat3dRotate(Hproc_handle proc_handle);
extern void HtsOpHomMat3dRotateLocal(Hproc_handle proc_handle);
extern void HtsOpHomMat3dScaleLocal(Hproc_handle proc_handle);
extern void HtsOpHomMat3dInvert(Hproc_handle proc_handle);
extern void HtsOpHomMat3dCompose(Hproc_handle proc_handle);
extern void HtsOpHomMat3dToPose(Hproc_handle proc_handle);
extern void HtsOpPoseCompose(Hproc_handle proc_handle);
extern void HtsOpProjectPointHomMat3d(Hproc_handle proc_handle);
extern void HtsOpProjectHomPointHomMat3d(Hproc_handle proc_handle);
extern void HtsOpQuatToHomMat3d(Hproc_handle proc_handle);
extern void HtsOpQuatCompose(Hproc_handle proc_handle);
extern void HtsOpPoseToDualQuat(Hproc_handle proc_handle);
extern void HtsOpDualQuatToPose(Hproc_handle proc_handle);
extern void HtsOpDualQuatCompose(Hproc_handle proc_handle);
extern void HtsOpAffineTransPixel(Hproc_handle proc_handle);
extern void HtsOpHomMat2dToAffinePar(Hproc_handle proc_handle);
extern void HtsOpZoomImageFactor(Hproc_handle proc_handle);
extern void HtsOpZoomImageSize(Hproc_handle proc_handle);
extern void HtsOpProjectiveTransPixel(Hproc_handle proc_handle);
extern void HtsOpProjectiveTransPoint2d(Hproc_handle proc_handle);
extern void HtsOpAffineTransContourXld(Hproc_handle proc_handle);
extern void HtsOpGenRectangle2ContourXld(Hproc_handle proc_handle);
extern void HtsOpCloseContoursXld(Hproc_handle proc_handle);
extern void HtsOpGenContourRegionXld(Hproc_handle proc_handle);
extern void HtsOpAreaCenterXld(Hproc_handle proc_handle);
extern void HtsOpCamParPoseToHomMat3d(Hproc_handle proc_handle);
extern void HtsOpFlushBuffer(Hproc_handle proc_handle);
extern void HtsOpCamParToCamMat(Hproc_handle proc_handle);
extern void HtsOpCamMatToCamPar(Hproc_handle proc_handle);
extern void HtsOpProjectiveTransImage(Hproc_handle proc_handle);
extern void HtsOpProjectiveTransImageSize(Hproc_handle proc_handle);
extern void HtsOpAffineTransImage(Hproc_handle proc_handle);
extern void HtsOpAffineTransImageSize(Hproc_handle proc_handle);
extern void HtsOpHomMat2dIdentity(Hproc_handle proc_handle);
extern void HtsOpHomMat2dTranslateLocal(Hproc_handle proc_handle);
extern void HtsOpHomMat2dRotateLocal(Hproc_handle proc_handle);
extern void HtsOpHomMat2dScale(Hproc_handle proc_handle);
extern void HtsOpHomMat2dScaleLocal(Hproc_handle proc_handle);
extern void HtsOpHomMat2dCompose(Hproc_handle proc_handle);
extern void HtsOpHomMat2dInvert(Hproc_handle proc_handle);
extern void HtsOpHomMat2dTranspose(Hproc_handle proc_handle);
extern void HtsOpHomMat2dDeterminant(Hproc_handle proc_handle);
extern void HtsOpHomMat2dTranslate(Hproc_handle proc_handle);
extern void HtsOpHomMat2dRotate(Hproc_handle proc_handle);
extern void HtsOpAffineTransPoint2d(Hproc_handle proc_handle);

typedef struct HOpEntry
{
  HOpFunc  fn;      /* +0x00 */
  int32_t  status;  /* +0x08: 0 = unavailable, -1 = skipped */
  int32_t  pad;     /* +0x0c */
} HOpEntry;

static HOpEntry g_dispatch[HERRLITE_OP_COUNT];
static bool     g_registered = false;

/* Output slot helpers ------------------------------------------------------ */

static HProcParam* HtsOutSlot(HProcContext* ctx, int par)
{
  HProcParam** arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                                    HPROC_CTX_OUT_CTRL_BASE);
  return arr != NULL ? arr[par] : NULL;
}

static HProcParam* HtsInSlot(HProcContext* ctx, int par)
{
  HProcParam** arr = (HProcParam**)*(void**)(void*)((unsigned char*)ctx +
                                                    HPROC_CTX_IN_CTRL_BASE);
  return arr != NULL ? arr[par] : NULL;
}

/* Store a string array in an output slot.  The tuple layer owns the pointers
   it is handed and frees them one by one, so the array has to be copied:
   handing over the static operator name table corrupted the heap as soon as
   get_operator_name ('', Names) released its result (measured: `hrun -d`
   answered 0xC0000374 for every script that dumped the full list). */
static Herror HtsStoreStringArray(HProcParam* slot, char const** values,
                                  int num)
{
  return HtsOutStringsSlot(slot, (char const* const*)values, (INT4_8)num);
}


/* get_operator_name (opid 1110) -------------------------------------------- */

/* Introspection operator behind halconc's T_get_operator_name: the pattern is
   matched as a substring of every registered name, in table order. */
static void HtsOpGetOperatorName(Hproc_handle proc)
{
  HProcInstance* p = (HProcInstance*)proc;
  HProcContext*  ctx = p->ctx;
  HProcParam*    in = HtsInSlot(ctx, 0);
  char const*    pattern = "";
  char const**   hits;
  int            count = HGVGet_NumOp();
  int            n = 0;
  int            i;

  if (in != NULL && in->type == HPROC_PARAM_TYPE_STRING && in->elem.s != NULL &&
      in->elem.s[0] != NULL)
    pattern = in->elem.s[0];

  if (count > HERRLITE_OP_COUNT)
    count = HERRLITE_OP_COUNT;

  hits = (char const**)malloc(sizeof(char const*) * (size_t)(count > 0 ? count : 1));
  if (hits == NULL)
    return;

  for (i = 0; i < count; i++)
  {
    char const* name = HOpName(i);
    if (name != NULL && strstr(name, pattern) != NULL)
      hits[n++] = name;
  }

  HtsStoreStringArray(HtsOutSlot(ctx, 0), hits, n);
  free((void*)hits);
}

/* ---- tuple_regexp_* (opid 110, 111, 112, 113) ---------------------------- *
 *
 * All four run the engine in source/hlib/tuple/regexp.c, which reproduces the
 * Perl compatible syntax documented for tuple_regexp_match.  The shipped
 * implementation lives in ../../source/hlib/tuple/HRegExp.c (string at
 * 0x1840ffc00, reached from tuple_regexp_select @0x183023c80).
 *
 * Expression is a tuple: element 0 is the pattern, the remaining elements are
 * options.  Measured against the shipped runtime:
 *
 *   tuple_regexp_select (D, 'abc')                    -> matches as written
 *   tuple_regexp_select (D, ['abc','ignore_case'])    -> also matches 'ABC'
 *   tuple_regexp_select (D, ['abc','invert_match'])   -> the complement
 *   tuple_regexp_select (D, ['abc','i'])              -> error 1302
 *
 * so an unknown option name is a control parameter error, not something to
 * ignore. */
static bool g_regexp_replace_all; /* set by HtsRegexpFromExpr for replace */

static HtsRegexp* HtsRegexpFromExpr(HProcParam* expr, bool* invert)
{
  int    flags = 0;
  INT4_8 i;

  *invert = false;
  g_regexp_replace_all = false;
  if (expr == NULL || expr->num < 1 || expr->type != HPROC_PARAM_TYPE_STRING)
    return NULL;
  for (i = 1; i < expr->num; i++)
  {
    char const* opt = HtsElemString(expr, i);

    if (opt == NULL)
      return NULL;
    if (strcmp(opt, "ignore_case") == 0)
      flags |= HTS_RE_ICASE;
    else if (strcmp(opt, "invert_match") == 0)
      *invert = true;
    else if (strcmp(opt, "replace_all") == 0)
      g_regexp_replace_all = true;
    else if (strcmp(opt, "legacy") == 0)
      ; /* accepted, no effect on byte oriented matching */
    else
      return NULL; /* unknown option: the caller answers 1302 */
  }
  {
    char const* pattern = HtsElemString(expr, 0);
    size_t      err     = 0;

    if (pattern == NULL)
      return NULL;
    return HtsRegexpCompile(pattern, flags, &err);
  }
}

/* tuple_regexp_select ( : : Data, Expression : Selection)
 *
 * Keeps the Data elements the expression matches, in input order. */
static void HtsOpTupleRegexpSelect(Hproc_handle proc)
{
  HProcInstance* p    = (HProcInstance*)proc;
  HProcContext*  ctx  = p->ctx;
  HProcParam*    data = HtsInSlot(ctx, 0);
  HProcParam*    expr = HtsInSlot(ctx, 1);
  bool           invert = false;
  HtsRegexp*     re     = HtsRegexpFromExpr(expr, &invert);
  char const**   out;
  INT4_8         n = 0;
  INT4_8         i;

  if (re == NULL)
  {
    HProcFail(proc, 1302); /* wrong value of control parameter 2 */
    return;
  }
  if (data == NULL || data->type != HPROC_PARAM_TYPE_STRING || data->num <= 0)
  {
    HtsRegexpFree(re);
    HtsStoreStringArray(HtsOutSlot(ctx, 0), NULL, 0);
    return;
  }
  out = (char const**)calloc((size_t)data->num, sizeof(char const*));
  if (out == NULL)
  {
    HtsRegexpFree(re);
    HProcFail(proc, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < data->num; i++)
  {
    char const* text = HtsElemString(data, i);
    int         hit;

    if (text == NULL)
      continue;
    hit = HtsRegexpSearch(re, text, strlen(text), 0, NULL, NULL) == 1;
    if (invert)
      hit = !hit;
    if (hit)
      out[n++] = text;
  }
  HtsStoreStringArray(HtsOutSlot(ctx, 0), out, (int)n);
  free((void*)out);
  HtsRegexpFree(re);
}

/* tuple_regexp_match ( : : Data, Expression : Matches)
 *
 * With a single input string that has capturing groups the shipped runtime
 * answers every captured substring (measured: ('ab12cd', '([a-z]+)([0-9]+)')
 * -> ["ab","12"]); otherwise it answers one string per input, empty when the
 * expression does not match.  Only the whole match is reproduced here, which
 * is what the one-argument form needs. */
static void HtsOpTupleRegexpMatch(Hproc_handle proc)
{
  HProcInstance* p    = (HProcInstance*)proc;
  HProcContext*  ctx  = p->ctx;
  HProcParam*    data = HtsInSlot(ctx, 0);
  HProcParam*    expr = HtsInSlot(ctx, 1);
  bool           invert = false;
  HtsRegexp*     re     = HtsRegexpFromExpr(expr, &invert);
  char const**   out;
  bool*          owned;
  INT4_8         n;
  INT4_8         i;

  (void)invert;
  if (re == NULL)
  {
    HProcFail(proc, 1302);
    return;
  }
  if (data == NULL || data->type != HPROC_PARAM_TYPE_STRING || data->num <= 0)
  {
    HtsRegexpFree(re);
    HtsStoreStringArray(HtsOutSlot(ctx, 0), NULL, 0);
    return;
  }
  n     = data->num;
  out   = (char const**)calloc((size_t)n, sizeof(char const*));
  owned = (bool*)calloc((size_t)n, sizeof(bool));
  if (out == NULL || owned == NULL)
  {
    free(out);
    free(owned);
    HtsRegexpFree(re);
    HProcFail(proc, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    char const* text = HtsElemString(data, i);
    size_t      ms   = 0;
    size_t      me   = 0;

    out[i] = "";
    if (text == NULL)
      continue;
    if (HtsRegexpSearch(re, text, strlen(text), 0, &ms, &me) == 1)
    {
      size_t len = me - ms;
      char*  buf = (char*)malloc(len + 1);

      if (buf == NULL)
        continue;
      memcpy(buf, text + ms, len);
      buf[len] = '\0';
      out[i]   = buf;
    }
  }
  for (i = 0; i < n; i++)
    owned[i] = out[i] != NULL && out[i][0] != '\0';
  HtsStoreStringArray(HtsOutSlot(ctx, 0), out, (int)n);
  for (i = 0; i < n; i++)
    if (owned[i])
      free((void*)out[i]);
  free(owned);
  free((void*)out);
  HtsRegexpFree(re);
}

/* tuple_regexp_replace ( : : Data, Expression, Replace : Result)
 *
 * Replaces every match with Replace.  The shipped runtime supports $1 style
 * back references in Replace; only a literal replacement is reproduced. */
static void HtsOpTupleRegexpReplace(Hproc_handle proc)
{
  HProcInstance* p    = (HProcInstance*)proc;
  HProcContext*  ctx  = p->ctx;
  HProcParam*    data = HtsInSlot(ctx, 0);
  HProcParam*    expr = HtsInSlot(ctx, 1);
  HProcParam*    reps = HtsInSlot(ctx, 2);
  bool           invert = false;
  HtsRegexp*     re     = HtsRegexpFromExpr(expr, &invert);
  char const**   out;
  bool*          owned;
  INT4_8         n;
  INT4_8         i;

  (void)invert;
  if (re == NULL)
  {
    HProcFail(proc, 1302);
    return;
  }
  if (reps == NULL || reps->num < 1 || reps->type != HPROC_PARAM_TYPE_STRING)
  {
    HtsRegexpFree(re);
    HProcFail(proc, 1201);
    return;
  }
  if (data == NULL || data->type != HPROC_PARAM_TYPE_STRING || data->num <= 0)
  {
    HtsRegexpFree(re);
    HtsStoreStringArray(HtsOutSlot(ctx, 0), NULL, 0);
    return;
  }
  n     = data->num;
  out   = (char const**)calloc((size_t)n, sizeof(char const*));
  owned = (bool*)calloc((size_t)n, sizeof(bool));
  if (out == NULL || owned == NULL)
  {
    free(out);
    free(owned);
    HtsRegexpFree(re);
    HProcFail(proc, H_MSG_FAIL);
    return;
  }
  for (i = 0; i < n; i++)
  {
    char const* text = HtsElemString(data, i);
    size_t      len;
    size_t      from = 0;
    size_t      cap;
    size_t      used = 0;
    char*       buf;
    bool        any = false;

    if (text == NULL)
    {
      out[i] = "";
      continue;
    }
    len = strlen(text);
    cap = len + 1;
    buf = (char*)malloc(cap);
    if (buf == NULL)
    {
      out[i] = "";
      continue;
    }
    for (;;)
    {
      size_t ms = 0, me = 0;
      size_t rep_len;
      char const* rep = HtsElemString(reps, 0);

      if (HtsRegexpSearch(re, text, len, from, &ms, &me) != 1)
        break;
      rep_len = rep != NULL ? strlen(rep) : 0;
      while (used + (ms - from) + rep_len + 1 > cap)
      {
        char* nb;

        cap *= 2;
        nb = (char*)realloc(buf, cap);
        if (nb == NULL)
          break;
        buf = nb;
      }
      memcpy(buf + used, text + from, ms - from);
      used += ms - from;
      if (rep_len > 0)
      {
        memcpy(buf + used, rep, rep_len);
        used += rep_len;
      }
      any  = true;
      from = me;
      if (me == ms)
      {
        /* an empty match: copy one byte and advance so the loop terminates */
        if (from < len)
          buf[used++] = text[from];
        from++;
        if (from > len)
          break;
      }
      if (!g_regexp_replace_all)
        break;
    }
    if (any)
    {
      size_t rest = len - (from <= len ? from : len);

      while (used + rest + 1 > cap)
      {
        char* nb;

        cap *= 2;
        nb = (char*)realloc(buf, cap);
        if (nb == NULL)
          break;
        buf = nb;
      }
      memcpy(buf + used, text + from, rest);
      used += rest;
      buf[used] = '\0';
      out[i]    = buf;
    }
    else
    {
      /* no match: hand back a private copy.  Aliasing the input string here
         broke tuple_regexp_replace when the same variable was both input and
         output -- HtsOutStringsSlot released the old element block before it
         read the values, which left the aliased pointers dangling and the
         result empty (measured with procedures/general/list_image_files.hdvp,
         where ImageFilesTmp is replaced in place). */
      size_t copy_len = len + 1;

      free(buf);
      buf = (char*)malloc(copy_len);
      if (buf != NULL)
        memcpy(buf, text, copy_len);
      out[i] = buf != NULL ? buf : "";
    }
  }
  /* Ownership has to be recorded BEFORE the result is stored: once the slot
     holds the new tuple the input strings it aliased may already be gone, and
     reading them again here corrupted the heap when the same variable was both
     input and output. */
  for (i = 0; i < n; i++)
    owned[i] = out[i] != NULL && out[i] != HtsElemString(data, i);
  HtsStoreStringArray(HtsOutSlot(ctx, 0), out, (int)n);
  for (i = 0; i < n; i++)
    if (owned[i])
      free((void*)out[i]);
  free(owned);
  free((void*)out);
  HtsRegexpFree(re);
}

/* tuple_regexp_test (opid 111) --------------------------------------------- */

/* tuple_regexp_test (Data, Expression : : : NumMatches).
 *
 * NumMatches is ONE integer: the number of Data elements that match.  A single
 * element that matches twice still counts once, and two matching elements
 * answer 2 (measured with bin/hrun.exe, see tests/hdev/rx4.hdev).
 *
 * The expression goes through the same engine as tuple_regexp_select; the
 * shipped HDevelop drives this operator with the line continuation pattern
 * (a literal backslash, optional whitespace, a newline), which is just a
 * regular expression like any other. */
static void HtsOpTupleRegexpTest(Hproc_handle proc)
{
  HProcInstance* p     = (HProcInstance*)proc;
  HProcContext*  ctx   = p->ctx;
  HProcParam*    data  = HtsInSlot(ctx, 0);
  HProcParam*    expr  = HtsInSlot(ctx, 1);
  bool           invert = false;
  HtsRegexp*     re     = HtsRegexpFromExpr(expr, &invert);
  INT4_8         matches = 0;
  INT4_8         i;

  if (re == NULL)
  {
    HProcFail(proc, 1302);
    return;
  }
  if (data != NULL && data->type == HPROC_PARAM_TYPE_STRING)
  {
    for (i = 0; i < data->num; i++)
    {
      char const* text = HtsElemString(data, i);
      int         hit;

      if (text == NULL)
        continue;
      hit = HtsRegexpSearch(re, text, strlen(text), 0, NULL, NULL) == 1;
      if (invert)
        hit = !hit;
      if (hit)
        matches++;
    }
  }
  HtsRegexpFree(re);
  HtsOutLongs(proc, 0, &matches, 1);
}

/* get_chapter_info (opid 1118) --------------------------------------------- */

/* get_chapter_info (Chapter : : : Children).  Measured with bin/hrun.exe: an
   empty Chapter answers the top level list (1D Measuring, 2D Metrology, ...)
   and a chapter name answers its sections (Segmentation gives Classification,
   Edges, Maximally Stable Extremal Regions, Region Growing, Threshold, ...).
   HDevelop walks this while it builds the help tree. */
static void HtsOpGetChapterInfo(Hproc_handle proc)
{
  HProcInstance* p = (HProcInstance*)proc;
  HProcContext*  ctx = p->ctx;
  HProcParam*    in = HtsInSlot(ctx, 0);
  char const*    chapter = NULL;
  char const*    list[512];
  int            n;

  if (in != NULL && in->type == HPROC_PARAM_TYPE_STRING)
    chapter = HtsElemString(in, 0);
  if (chapter == NULL)
    chapter = "";
  n = HtsOpChapterChildren(chapter, list, (int)(sizeof list / sizeof list[0]));
  HtsStoreStringArray(HtsOutSlot(ctx, 0), list, n);
}

#define HTS_PKG_SYNTH_MAX 64

extern int32_t HLIGetPkgOpArity(int32_t opid, int field);
extern char const* HtsPkgOpTypeCodes(int opid, int section);
extern int HtsPkgOpModuleId(int opid);

/* get_param_types (opid 1111) ---------------------------------------------- */

/* The table stores the names exactly as the shipped get_param_types reports
   them, separated by '|', so only these eight literals can appear. */
static char const* const HtsTypeNameTable[] = {
    "real", "integer", "string", "unknown",
    "real tuple", "integer tuple", "string tuple", "unknown tuple"};

static char const* HtsTypeNameToken(char const* s, size_t len)
{
  size_t i;

  for (i = 0; i < sizeof(HtsTypeNameTable) / sizeof(HtsTypeNameTable[0]); i++)
  {
    if (strlen(HtsTypeNameTable[i]) == len &&
        memcmp(HtsTypeNameTable[i], s, len) == 0)
      return HtsTypeNameTable[i];
  }
  return "unknown";
}

/* Expand one '|' separated spec into the element list of an output tuple. */
static Herror HtsStoreTypeList(HProcParam* slot, char const* spec)
{
  char const** names;
  char const*  cur;
  size_t       count = 0;
  size_t       k = 0;
  Herror       err;

  if (slot == NULL)
    return H_MSG_FAIL;

  if (spec == NULL || spec[0] == '\0')
    return HtsStoreStringArray(slot, NULL, 0);

  for (cur = spec; *cur != '\0'; cur++)
    if (*cur == '|')
      count++;
  count++;

  names = (char const**)malloc(count * sizeof(char const*));
  if (names == NULL)
    return H_MSG_FAIL;

  cur = spec;
  while (k < count)
  {
    char const* bar = strchr(cur, '|');
    size_t      len = bar != NULL ? (size_t)(bar - cur) : strlen(cur);
    names[k++] = HtsTypeNameToken(cur, len);
    if (bar == NULL)
      break;
    cur = bar + 1;
  }

  err = HtsStoreStringArray(slot, names, (int)k);
  free((void*)names);
  return err;
}

static void HtsOpGetParamTypes(Hproc_handle proc)
{
  HProcInstance* p = (HProcInstance*)proc;
  HProcContext*  ctx = p->ctx;
  HProcParam*    in = HtsInSlot(ctx, 0);
  char const*    name = NULL;
  int            id;

  if (in != NULL && in->type == HPROC_PARAM_TYPE_STRING && in->elem.s != NULL)
    name = in->elem.s[0];
  if (name == NULL)
    return;

  id = HOpIdByName(name);
  if (id < 0 || id >= g_operator_types_count)
  {
    /* Extension package operator: answer the two control type lists from the
       registered HOIID_ParameterType codes (i/f/s/h, uppercase = tuple), so
       HDevelop's operator browser sees lists as long as the arity. */
    if (id >= g_operator_cnames_count)
    {
      int s;

      for (s = 0; s < 2; s++)
      {
        char const* codes = HtsPkgOpTypeCodes(id, s + 2);
        char const* list[HTS_PKG_SYNTH_MAX];
        int         n = HLIGetPkgOpArity(id, s + 2);
        int         k;

        if (n < 0 || n > HTS_PKG_SYNTH_MAX)
          n = 0;
        if (codes == NULL)
        {
          for (k = 0; k < n; k++)
            list[k] = "unknown";
        }
        else
        {
          for (k = 0; k < n; k++)
          {
            char c = codes[k] != '\0' ? codes[k] : 'i';
            int  tuple = (c >= 'A' && c <= 'Z');

            switch (tuple ? c - 'A' + 'a' : c)
            {
            case 'f': list[k] = tuple ? "real tuple" : "real"; break;
            case 's': list[k] = tuple ? "string tuple" : "string"; break;
            case 'h': list[k] = "handle"; break;
            case 'i':
            default:  list[k] = tuple ? "integer tuple" : "integer"; break;
            }
          }
        }
        HtsStoreStringArray(HtsOutSlot(ctx, s), (char const**)list, n);
      }
    }
    return;
  }

  HtsStoreTypeList(HtsOutSlot(ctx, 0), g_operator_types[id].in_ctrl_types);
  HtsStoreTypeList(HtsOutSlot(ctx, 1), g_operator_types[id].out_ctrl_types);
}

/* get_param_names (opid 1113) --------------------------------------------- */

/* Emit one '|' separated field as a string tuple; an empty field is the empty
   tuple, and a single name is a scalar string (measured: threshold answers
   InpObjPar = "Image" and InpCtrlPar = ["MinGray", "MaxGray"]). */
static void HtsEmitSeparated(Hproc_handle proc, int par, char const* spec,
                             char sep, bool restore_breaks)
{
  size_t len = spec != NULL ? strlen(spec) : 0;
  char*  buf;
  char** ptrs;
  char*  at;
  int    n = 0;

  if (len == 0)
  {
    HtsOutStrings(proc, par, NULL, 0);
    return;
  }
  buf  = (char*)malloc(len + 1);
  ptrs = (char**)malloc(sizeof(char*) * (len + 1));
  if (buf == NULL || ptrs == NULL)
  {
    free(buf);
    free(ptrs);
    return;
  }
  memcpy(buf, spec, len + 1);
  if (restore_breaks)
  {
    char* q;
    for (q = buf; *q != '\0'; q++)
      if (*q == '\002')
        *q = '\n';
  }
  at = buf;
  for (;;)
  {
    char* bar = strchr(at, sep);

    if (bar != NULL)
      *bar = '\0';
    ptrs[n++] = at;
    if (bar == NULL)
      break;
    at = bar + 1;
  }
  HtsOutStrings(proc, par, (char const* const*)ptrs, n);
  free(ptrs);
  free(buf);
}

static void HtsEmitPipeList(Hproc_handle proc, int par, char const* spec)
{
  HtsEmitSeparated(proc, par, spec, '|', false);
}


/* Four outputs: InpObjPar, OutpObjPar, InpCtrlPar, OutpCtrlPar.  An unknown or
   empty name answers 8000, a non string 1201 and several values 1401 (all
   three measured with bin/hrun.exe). */
static void HtsOpGetParamNames(Hproc_handle proc)
{
  HProcInstance* p = (HProcInstance*)proc;
  HProcContext*  ctx = p->ctx;
  HProcParam*    in = HtsInSlot(ctx, 0);
  char const*    entry;
  char const*    field[5];
  char const*    cur;
  int            i;

  if (in == NULL || in->type != HPROC_PARAM_TYPE_STRING || in->elem.s == NULL)
  {
    HProcFail(proc, HTS_ERR_WRONG_TYPE);
    return;
  }
  if (in->num != 1)
  {
    HProcFail(proc, HTS_ERR_WRONG_NUM_VALUES);
    return;
  }
  if (in->elem.s[0] == NULL || in->elem.s[0][0] == '\0')
  {
    HProcFail(proc, HTS_ERR_UNKNOWN_OPERATOR);
    return;
  }
  entry = HtsOpParamNames(in->elem.s[0]);
  if (entry == NULL)
  {
    int opid = HOpIdByName(in->elem.s[0]);

    /* Three internal operators (send_key_press_event, send_key_release_event,
       test_access) are dispatchable but absent from the dumped tables, so a
       name the engine knows answers the empty tuple instead of 8000. */
    if (opid >= 0)
    {
      /* Extension package operators: HDevelop's operator browser consumes the
         four name lists together with the registered arity and throws (abort,
         "signal 22") on lists shorter than the arity, so answer one
         placeholder per parameter.  Real names would come from
         HOIID_ParameterName, which hcomp does not emit for this tree. */
      if (opid >= g_operator_cnames_count)
      {
        static char const* const ph = "unknown";
        char const*          fill[HTS_PKG_SYNTH_MAX];
        int                  s;

        for (s = 0; s < 4; s++)
        {
          int n = HLIGetPkgOpArity(opid, s);
          int k;

          if (n < 0 || n > HTS_PKG_SYNTH_MAX)
            n = 0;
          for (k = 0; k < n; k++)
            fill[k] = ph;
          HtsOutStrings(proc, s, (n > 0) ? (char const* const*)fill : NULL, n);
        }
        return;
      }
      HtsEmitPipeList(proc, 0, NULL);
      HtsEmitPipeList(proc, 1, NULL);
      HtsEmitPipeList(proc, 2, NULL);
      HtsEmitPipeList(proc, 3, NULL);
      return;
    }
    HProcFail(proc, HTS_ERR_UNKNOWN_OPERATOR);
    return;
  }
  cur = entry;
  for (i = 0; i < 5; i++)
  {
    field[i] = cur;
    cur += strlen(cur) + 1;
  }
  HtsEmitPipeList(proc, 0, field[1]);
  HtsEmitPipeList(proc, 1, field[2]);
  HtsEmitPipeList(proc, 2, field[3]);
  HtsEmitPipeList(proc, 3, field[4]);
}


/* HTS_META_LOG: record an unsupported get_operator_info / get_param_info
   InfoName so the required vocabulary can be recovered from one run. */
static void HtsLogMetaRequest(int opid, char const* name, char const* param,
                              char const* info)
{
  static FILE* f = NULL;
  static int   init = 0;

  if (!init)
  {
    char const* p = getenv("HTS_META_LOG");

    init = 1;
    if (p != NULL && p[0] != '\0')
      f = fopen(p, "a");
  }
  if (f != NULL)
  {
    if (param != NULL)
      fprintf(f, "%d %s %s %s\n", opid, name, param,
              info != NULL ? info : "");
    else
      fprintf(f, "%d %s - %s\n", opid, name, info != NULL ? info : "");
    fflush(f);
  }
}

/* get_operator_info (opid 1114) -------------------------------------------- */

/* The seven info names the shipped runtime accepts, in table order; the fields
   of the generated entry follow the name. */
static char const* const g_info_names[] = {
    "module", "parallelization", "parallel_method", "short", "see_also",
    "attention", "compute_device", "result_state"};

/* Concatenate the four parameter name lists of an operator into one tuple. */
static void HtsEmitAllParamNames(Hproc_handle proc, char const* entry)
{
  char const* field[5];
  char const* cur = entry;
  char*       joined;
  size_t      size = 1;
  int         i;

  for (i = 0; i < 5; i++)
  {
    field[i] = cur;
    size += strlen(cur) + 1;
    cur += strlen(cur) + 1;
  }
  joined = (char*)malloc(size);
  if (joined == NULL)
    return;
  joined[0] = '\0';
  for (i = 1; i < 5; i++)
  {
    if (field[i][0] == '\0')
      continue;
    if (joined[0] != '\0')
      strcat(joined, "|");
    strcat(joined, field[i]);
  }
  HtsEmitPipeList(proc, 0, joined);
  free(joined);
}

/* get_operator_info (OperatorName, InfoName : : Info).  Measured against
   bin/hrun.exe: an unknown InfoName answers 1302, an unknown operator 8000, a
   non string parameter 1201 and several values 1401.  'parameter' is not part
   of the documentation table -- it is the four parameter name lists joined. */
static void HtsOpGetOperatorInfo(Hproc_handle proc)
{
  HProcInstance* p = (HProcInstance*)proc;
  HProcContext*  ctx = p->ctx;
  HProcParam*    op = HtsInSlot(ctx, 0);
  HProcParam*    inf = HtsInSlot(ctx, 1);
  char const*    name;
  char const*    info;
  char const*    entry;
  char const*    field[9];
  char const*    cur;
  int            i;

  if (op == NULL || inf == NULL ||
      op->type != HPROC_PARAM_TYPE_STRING || op->elem.s == NULL ||
      inf->type != HPROC_PARAM_TYPE_STRING || inf->elem.s == NULL)
  {
    HProcFail(proc, HTS_ERR_WRONG_TYPE);
    return;
  }
  if (op->num != 1 || inf->num != 1)
  {
    HProcFail(proc, HTS_ERR_WRONG_NUM_VALUES);
    return;
  }
  name = op->elem.s[0];
  info = inf->elem.s[0];
  {
    char const* dbg = getenv("HTS_GOPINFO_LOG");

    if (dbg != NULL && dbg[0] != '\0')
    {
      FILE* f = fopen(dbg, "a");

      if (f != NULL)
      {
        fprintf(f, "gopinfo-log %s %s\n", name != NULL ? name : "?",
                info != NULL ? info : "?");
        fflush(f);
        fclose(f);
      }
    }
  }
  if (name == NULL || name[0] == '\0')
  {
    HProcFail(proc, HTS_ERR_UNKNOWN_OPERATOR);
    return;
  }
  if (info != NULL && strcmp(info, "parameter") == 0)
  {
    entry = HtsOpParamNames(name);
    if (entry == NULL)
    {
      int opid = HOpIdByName(name);

      /* Extension package operator: answer the synthesized placeholder
         names joined the same way ('unknown|unknown' for two). */
      if (opid >= g_operator_cnames_count)
      {
        char joined[HTS_PKG_SYNTH_MAX * 8 + 1];
        int  s;

        joined[0] = '\0';
        for (s = 0; s < 4; s++)
        {
          int n = HLIGetPkgOpArity(opid, s);
          int k;

          if (n < 0)
            n = 0;
          for (k = 0; k < n; k++)
          {
            if (joined[0] != '\0')
              strcat(joined, "|");
            strcat(joined, "unknown");
          }
        }
        HtsEmitPipeList(proc, 0, joined);
        return;
      }
      HProcFail(proc, HTS_ERR_UNKNOWN_OPERATOR);
      return;
    }
    HtsEmitAllParamNames(proc, entry);
    return;
  }
  if (info != NULL && strcmp(info, "chapter") == 0)
  {
    /* Two elements: the top level chapter and the section inside it.  Measured
       with bin/hrun.exe: threshold answers ["Segmentation", "Threshold"] and
       disp_line answers ["Graphics", ...].  HDevelop asks this for every
       operator while it builds the help tree, and answering 1302 there made the
       IDE abort with signal 22. */
    HOpChapter const* ch = HtsOpChapter(name);

    if (ch != NULL)
    {
      char const* pair[2];

      pair[0] = ch->chapter;
      pair[1] = ch->section;
      /* The shipped runtime drops trailing empty fields (measured with
         bin/hrun.exe): an operator with neither chapter nor section answers
         the empty tuple (test_access -> num 0), one with only a chapter
         answers that single name (align_metrology_model -> num 1, "2D
         Metrology") and a full pair answers two (threshold -> "Segmentation",
         "Threshold").  Always answering two made HDevelop abort with
         signal 22 while it built the help tree. */
      if (pair[1][0] != '\0')
        HtsStoreStringArray(HtsOutSlot(ctx, 0), pair, 2);
      else if (pair[0][0] != '\0')
        HtsStoreStringArray(HtsOutSlot(ctx, 0), pair, 1);
      else
        HtsStoreStringArray(HtsOutSlot(ctx, 0), NULL, 0);
      return;
    }
  }
  if (info != NULL && strcmp(info, "warning") == 0)
  {
    /* Measured with bin/hrun.exe: no operator carries a warning here and the
       shipped runtime answers the empty tuple. */
    if (HOpIdByName(name) >= 0)
    {
      HtsEmitPipeList(proc, 0, NULL);
      return;
    }
  }
  entry = HtsOpDocInfo(name);
  if (entry == NULL)
  {
    if (HOpIdByName(name) >= 0)
    {
      /* Extension package operator: no documentation table entry, but
         HDevelop reads several of these answers as SCALARS through the
         C++ interface (an empty tuple then aborts it with #7001 while
         the IDE shuts down).  Answer single, non-empty defaults; keep
         'warning' and 'chapter' empty tuples, which the caller consumes
         as tuples (an empty chapter pair is what the shipped runtime
         answers for undocumented operators as well). */
      if (info != NULL && strcmp(info, "parameter") == 0)
      {
        HtsEmitPipeList(proc, 0, "unknown");
        return;
      }
      if (info != NULL && strcmp(info, "chapter") == 0)
      {
        HtsStoreStringArray(HtsOutSlot(ctx, 0), NULL, 0);
        return;
      }
      if (info != NULL && strcmp(info, "module") == 0)
      {
        int mid = HtsPkgOpModuleId(HOpIdByName(name));

        HtsEmitSeparated(proc, 0,
                         mid != 0 ? "foundation" : "foundation", '\001', true);
        return;
      }
      if (info != NULL &&
          (strcmp(info, "short") == 0 || strcmp(info, "see_also") == 0 ||
           strcmp(info, "attention") == 0 ||
           strcmp(info, "parallelization") == 0 ||
           strcmp(info, "parallel_method") == 0 ||
           strcmp(info, "compute_device") == 0 ||
           strcmp(info, "result_state") == 0))
      {
        HtsEmitSeparated(proc, 0, "unknown", '\001', true);
        return;
      }
      if (info != NULL && strcmp(info, "warning") == 0)
      {
        HtsEmitPipeList(proc, 0, NULL);
        return;
      }
      HtsLogMetaRequest(1114, name, NULL, info);
      HProcFail(proc, HTS_ERR_WRONG_CTRL_PAR_INFO);
      return;
    }
    HProcFail(proc, HTS_ERR_UNKNOWN_OPERATOR);
    return;
  }
  if (info == NULL)
  {
    HProcFail(proc, HTS_ERR_WRONG_TYPE);
    return;
  }
  for (i = 0; i < 8; i++)
  {
    if (strcmp(info, g_info_names[i]) != 0)
      continue;
    cur = entry;
    {
      int k;
      for (k = 0; k < 9; k++)
      {
        field[k] = cur;
        cur += strlen(cur) + 1;
      }
    }
    if (field[i + 1][0] == '\0')
    {   /* HDevelop reads a zero length answer as a broken scan and throws, so
           every operator whose field is empty is recorded here. */
      char const* dbg = getenv("HTS_GOI_EMPTY_LOG");

      if (dbg != NULL && dbg[0] != '\0')
      {
        FILE* f = fopen(dbg, "a");

        if (f != NULL)
        {
          fprintf(f, "%s | %s\n", name, info != NULL ? info : "?");
          fclose(f);
        }
      }
    }
    HtsEmitSeparated(proc, 0, field[i + 1], '\001', true);
    return;
  }
  HtsLogMetaRequest(1114, name, NULL, info);
  HProcFail(proc, HTS_ERR_WRONG_CTRL_PAR_INFO);
}

/* get_param_info (opid 1115) ----------------------------------------------- */

/* get_param_info (OperatorName, ParamName, InfoName : : Info).  Measured with
   bin/hrun.exe: an unknown operator answers 8000, an unknown parameter for that
   operator 5226 and an unknown InfoName 1303.  'sem_type' is one string,
   'type_list' a string tuple.  The shipped runtime also answers 'values' and
   'value_list'; those are not dumped (a value list mixes integers and strings,
   so the table would need a type tag per element) and answer 1303 here. */
static void HtsOpGetParamInfo(Hproc_handle proc)
{
  HProcInstance* p = (HProcInstance*)proc;
  HProcContext*  ctx = p->ctx;
  HProcParam*    op = HtsInSlot(ctx, 0);
  HProcParam*    par = HtsInSlot(ctx, 1);
  HProcParam*    inf = HtsInSlot(ctx, 2);
  char const*    name;
  char const*    param;
  char const*    info;
  char const*    entry;
  char const*    sem;
  char const*    types = NULL;

  if (op == NULL || par == NULL || inf == NULL ||
      op->type != HPROC_PARAM_TYPE_STRING || op->elem.s == NULL ||
      par->type != HPROC_PARAM_TYPE_STRING || par->elem.s == NULL ||
      inf->type != HPROC_PARAM_TYPE_STRING || inf->elem.s == NULL)
  {
    HProcFail(proc, HTS_ERR_WRONG_TYPE);
    return;
  }
  if (op->num != 1 || par->num != 1 || inf->num != 1)
  {
    HProcFail(proc, HTS_ERR_WRONG_NUM_VALUES);
    return;
  }
  name  = op->elem.s[0];
  param = par->elem.s[0];
  info  = inf->elem.s[0];
  if (name == NULL || name[0] == '\0')
  {
    HProcFail(proc, HTS_ERR_UNKNOWN_OPERATOR);
    return;
  }
  {   /* HTS_GPINFO_LOG records what HDevelop asks and what the answer is: the
         operator/param/info triple plus the result, appended once the body has
         decided.  A trailing line with a non-2 result is the query that made
         the IDE throw. */
    char const* dbg = getenv("HTS_GPINFO_LOG");

    if (dbg != NULL && dbg[0] != '\0')
    {
      FILE* f = fopen(dbg, "a");
      if (f != NULL)
      {
        fprintf(f, "gpinfo %s | %s | %s\n", name,
                param != NULL ? param : "(null)", info != NULL ? info : "(null)");
        fclose(f);
      }
    }
  }
  entry = HtsOpParamTable(name);
  if (entry == NULL)
  {
    if (HOpIdByName(name) >= 0)
    {
      /* internal operator without dumped parameter data: the empty tuple keeps
         a scanning procedure going (get_param_info.hdev skips an empty answer) */
      HtsEmitPipeList(proc, 0, NULL);
      return;
    }
    HProcFail(proc, HTS_ERR_UNKNOWN_OPERATOR);
    return;
  }
  if (param == NULL || param[0] == '\0')
  {
    HProcFail(proc, HTS_ERR_WRONG_PARAM_NAME);
    return;
  }
  sem = HtsOpParamInfo(entry, param, &types);
  if (sem == NULL)
  {
    HProcFail(proc, HTS_ERR_WRONG_PARAM_NAME);
    return;
  }
  if (info != NULL && strcmp(info, "sem_type") == 0)
  {
    HtsStoreStringArray(HtsOutSlot(ctx, 0), &sem, sem[0] != '\0' ? 1 : 0);
    return;
  }
  if (info != NULL && strcmp(info, "type_list") == 0)
  {
    HtsEmitPipeList(proc, 0, types);
    return;
  }
  if (info != NULL && strcmp(info, "default_type") == 0)
  {
    /* Measured with bin/hrun.exe: the dumped type list is exactly the answer,
       e.g. disp_line/Row1 'real' and disp_line/WindowHandle 'handle'. */
    HtsEmitPipeList(proc, 0, types);
    return;
  }
  if (info != NULL && strcmp(info, "modified") == 0)
  {
    /* Measured with bin/hrun.exe: the shipped runtime answers the empty tuple
       so that HDevelop shows the parameter as unmodified. */
    HtsEmitPipeList(proc, 0, NULL);
    return;
  }
  if (info != NULL && strcmp(info, "default_value") == 0)
  {
    /* The shipped runtime answers one value per control parameter and the
       empty tuple for object parameters and handles (measured with
       bin/hrun.exe, see tools/data/operator_defaults.txt). */
    HOpDefaultValue const* dv = HtsOpDefaultValue(name, param);

    if (dv != NULL && dv->type == 'I')
    {
      INT4_8 v = (INT4_8)strtoll(dv->value, NULL, 10);

      HtsOutLongs(proc, 0, &v, 1);
      return;
    }
    if (dv != NULL && dv->type == 'R')
    {
      double v = strtod(dv->value, NULL);

      HtsOutDoubles(proc, 0, &v, 1);
      return;
    }
    if (dv != NULL && dv->type == 'S')
    {
      char const* v = dv->value;

      HtsOutStrings(proc, 0, &v, 1);
      return;
    }
    HtsEmitPipeList(proc, 0, NULL);
    return;
  }
  if (info != NULL &&
      (strcmp(info, "values") == 0 || strcmp(info, "value_list") == 0))
  {
    /* Both fields answer a MIXED tuple even when every element shares one
       type (measured: open_window/Mode/value_list is four strings and still
       reports tuple_type 8), so the table keeps a type tag per element and the
       result is published as a mixed tuple.  Answering the empty tuple here
       made HDevelop abort with signal 22 while it built the parameter model. */
    if (getenv("HTS_NOVALUES") != NULL)
    {
      HtsEmitPipeList(proc, 0, NULL);
      return;
    }
    HOpValueList const* vl = HtsOpValueList(name, param, info);

    if (vl != NULL)
    {
      HtsOutElem  elems[64];
      char const* cur = vl->items;
      int         n = 0;

      memset(elems, 0, sizeof elems);
      while (*cur != '\0' && n < (int)(sizeof elems / sizeof elems[0]))
      {
        char const* end = strchr(cur, ';');
        size_t      len = end != NULL ? (size_t)(end - cur) : strlen(cur);
        char        tag = cur[0];
        char        buf[128];

        if (len > 2 && len - 2 < sizeof buf)
        {
          memcpy(buf, cur + 2, len - 2);
          buf[len - 2] = '\0';
          if (tag == 's')
          {
            elems[n].kind = 2;
            elems[n].s    = buf;
            /* the string has to outlive the call: copy it into the block */
            {
              char* dup = (char*)malloc(len - 1);

              if (dup != NULL)
              {
                memcpy(dup, buf, len - 1);
                elems[n].s = dup;
              }
            }
          }
          else if (tag == 'r')
          {
            elems[n].kind = 1;
            elems[n].d    = strtod(buf, NULL);
          }
          else
          {
            elems[n].kind = 0;
            elems[n].l    = (INT4_8)strtoll(buf, NULL, 10);
          }
          n++;
        }
        if (end == NULL)
          break;
        cur = end + 1;
      }
      HtsOutMixedTuple(proc, 0, elems, n);
      {
        int k;

        for (k = 0; k < n; k++)
          if (elems[k].kind == 2 && elems[k].s != NULL)
            free((void*)elems[k].s);
      }
      return;
    }
    HtsEmitPipeList(proc, 0, NULL);
    return;
  }
  HtsLogMetaRequest(1115, name, param, info);
  HProcFail(proc, HTS_ERR_WRONG_CTRL_PAR_3);
}

/* get_param_num (opid 1112) ------------------------------------------------ */

static Herror HtsStoreLong(HProcParam* slot, INT4_8 value)
{
  if (slot == NULL)
    return H_MSG_FAIL;

  slot->value.l  = value;
  slot->type     = HPROC_PARAM_TYPE_LONG;
  slot->num      = 1;
  slot->capacity = 0;
  slot->flags    = 0;
  slot->elem.l   = &slot->value.l;
  return H_MSG_OK;
}

/* HTS_EARLY_LOG: record the paths that answer less than the documented number
   of outputs, because HDevelop throws (and aborts) when a scan finds a short
   tuple. */
static void HtsLogEarly(char const* what, char const* name)
{
  char const* p = getenv("HTS_EARLY_LOG");

  if (p != NULL && p[0] != '\0')
  {
    FILE* f = fopen(p, "a");

    if (f != NULL)
    {
      fprintf(f, "%s %s\n", what, name != NULL ? name : "(null)");
      fflush(f);
      fclose(f);
    }
  }
}

/* get_extended_error_info (opid 344): OperatorName, ErrorCode, ErrorMessage.

   HDevelop calls this after an operator to ask what went wrong and then shows
   that code.  The generated stub answered H_MSG_FAIL, so the call itself became
   a reported error 5 on the *previous* operator -- that is what turned a
   successful read_image into "Operator failed (FAIL)".  This tree keeps no
   extended error state, so the honest answer is "no error": an empty operator
   name, zero as the code and an empty message. */
static void HtsOpGetExtendedErrorInfo(Hproc_handle proc)
{
  HProcInstance* p = (HProcInstance*)proc;
  HProcContext*  ctx = p->ctx;
  char const*    empty[1];
  INT4_8         code = 0;

  empty[0] = "";
  HtsStoreStringArray(HtsOutSlot(ctx, 0), empty, 1);
  HtsStoreLong(HtsOutSlot(ctx, 1), code);
  HtsStoreStringArray(HtsOutSlot(ctx, 2), empty, 1);
}

/* Six outputs: CName, InpObjPar, OutpObjPar, InpCtrlPar, OutpCtrlPar, Type. */
static void HtsOpGetParamNum(Hproc_handle proc)
{
  HProcInstance*    p = (HProcInstance*)proc;
  HProcContext*     ctx = p->ctx;
  HProcParam*       in = HtsInSlot(ctx, 0);
  char const*       name = NULL;
  char const*       one[1];
  HOpCNameSpec const* spec;
  int               id;

  if (in != NULL && in->type == HPROC_PARAM_TYPE_STRING && in->elem.s != NULL)
    name = in->elem.s[0];
  if (name == NULL)
  {
    HtsLogEarly("gpn-early-name", NULL);
    HProcFail(proc, HTS_ERR_UNKNOWN_OPERATOR);
    return;
  }

  id = HOpIdByName(name);
  if (id < 0 || id >= g_operator_cnames_count)
  {
    /* The shipped runtime answers 8000 here (measured: get_param_num ('tuple_')
       and get_param_num ('no_such_op_xyz') both report "Unknown operator
       name").  Answering success without writing any output made HDevelop read
       a zero length result and abort with signal 22. */
    HtsLogEarly("gpn-early-id", name);
    HProcFail(proc, HTS_ERR_UNKNOWN_OPERATOR);
    return;
  }

  spec = &g_operator_cnames[id];

  one[0] = spec->cname;
  HtsStoreStringArray(HtsOutSlot(ctx, 0), one, spec->cname != NULL ? 1 : 0);
  HtsStoreLong(HtsOutSlot(ctx, 1), spec->num_in_obj);
  HtsStoreLong(HtsOutSlot(ctx, 2), spec->num_out_obj);
  HtsStoreLong(HtsOutSlot(ctx, 3), spec->num_in_ctrl);
  HtsStoreLong(HtsOutSlot(ctx, 4), spec->num_out_ctrl);
  one[0] = spec->kind;
  HtsStoreStringArray(HtsOutSlot(ctx, 5), one, spec->kind != NULL ? 1 : 0);
}

void HtsRegisterOperator(int opid, void (*fn)(Hproc_handle))
{
  if (opid < 0 || opid >= HERRLITE_OP_COUNT || fn == NULL)
    return;
  g_dispatch[opid].fn = fn;
  g_dispatch[opid].status = 1;
}

/* ---- extension package bodies ----------------------------------------------
   Package supply functions keep the shipped convention (Herror return), so a
   thunk adapts the package convention, reading the body from a side table. */
static Herror (*g_pkg_body[HERRLITE_OP_COUNT])(Hproc_handle);

static void HtsPkgThunk(Hproc_handle proc)
{
  int   opid = (int)((HProcInstance*)proc)->creator;
  Herror err;

  if (opid <= 0 || opid >= HERRLITE_OP_COUNT || g_pkg_body[opid] == NULL)
  {
    HProcFail(proc, HERRLITE_OP_UNAVAILABLE);
    return;
  }
  err = g_pkg_body[opid](proc);
  if (err != H_MSG_OK)
    HProcFail(proc, err);
}

Herror HtsOpRegisterPkgBody(int opid, Herror (*body)(Hproc_handle))
{
  if (opid <= 0 || opid >= HERRLITE_OP_COUNT || body == NULL)
    return H_MSG_FAIL;
  g_pkg_body[opid]   = body;
  g_dispatch[opid].fn = HtsPkgThunk;
  g_dispatch[opid].status = 1;
  return H_MSG_OK;
}

/* Registration ------------------------------------------------------------- */

extern void HtsExtPkgLoadAll(void);

static void HtsRegisterOperators(void)
{
  HtsExtPkgLoadAll();
  /* 'File' image acquisition backend (source/hlib/image/framegrabber.c). */
  g_dispatch[2031].fn = HtsOpOpenFramegrabber;
  g_dispatch[2031].status = 1;
  g_dispatch[2027].fn = HtsOpGrabImage;
  g_dispatch[2027].status = 1;
  g_dispatch[2030].fn = HtsOpCloseFramegrabber;
  g_dispatch[2030].status = 1;
  if (g_registered)
    return;
  g_dispatch[1110].fn = HtsOpGetOperatorName;
  g_dispatch[1110].status = 1;
  g_dispatch[1111].fn = HtsOpGetParamTypes;
  g_dispatch[1111].status = 1;
  g_dispatch[1118].fn = HtsOpGetChapterInfo;       g_dispatch[1118].status = 1;
  g_dispatch[111].fn = HtsOpTupleRegexpTest;        g_dispatch[111].status = 1;
  g_dispatch[110].fn = HtsOpTupleRegexpSelect;      g_dispatch[110].status = 1;
  g_dispatch[112].fn = HtsOpTupleRegexpReplace;     g_dispatch[112].status = 1;
  g_dispatch[113].fn = HtsOpTupleRegexpMatch;       g_dispatch[113].status = 1;
  g_dispatch[1112].fn = HtsOpGetParamNum;
  g_dispatch[1112].status = 1;
  g_dispatch[1113].fn = HtsOpGetParamNames;
  g_dispatch[1113].status = 1;
  g_dispatch[1114].fn = HtsOpGetOperatorInfo;
  g_dispatch[1114].status = 1;
  g_dispatch[1115].fn = HtsOpGetParamInfo;
  g_dispatch[1115].status = 1;

  HtsRegisterTupleOperators();
  g_dispatch[0].fn = HtsOpNotImplemented; /* union_cotangential_contours_xld */
  g_dispatch[1].fn = HtsOpNotImplemented; /* polar_trans_contour_xld_inv */
  g_dispatch[2].fn = HtsOpNotImplemented; /* polar_trans_contour_xld */
  g_dispatch[3].fn = HtsOpNotImplemented; /* gen_nurbs_interp */
  g_dispatch[4].fn = HtsOpNotImplemented; /* gen_contour_nurbs_xld */
  g_dispatch[5].fn = HtsOpNotImplemented; /* union2_closed_polygons_xld */
  g_dispatch[6].fn = HtsOpNotImplemented; /* union2_closed_contours_xld */
  g_dispatch[7].fn = HtsOpNotImplemented; /* symm_difference_closed_polygons_xld */
  g_dispatch[8].fn = HtsOpNotImplemented; /* symm_difference_closed_contours_xld */
  g_dispatch[9].fn = HtsOpNotImplemented; /* difference_closed_polygons_xld */
  g_dispatch[10].fn = HtsOpNotImplemented; /* difference_closed_contours_xld */
  g_dispatch[11].fn = HtsOpNotImplemented; /* intersection_closed_polygons_xld */
  g_dispatch[12].fn = HtsOpNotImplemented; /* intersection_closed_contours_xld */
  g_dispatch[13].fn = HtsOpNotImplemented; /* union_cocircular_contours_xld */
  g_dispatch[16].fn = HtsOpNotImplemented; /* sort_contours_xld */
  g_dispatch[17].fn = HtsOpNotImplemented; /* merge_cont_line_scan_xld */
  g_dispatch[18].fn = HtsOpNotImplemented; /* read_polygon_xld_arc_info */
  g_dispatch[19].fn = HtsOpNotImplemented; /* write_polygon_xld_arc_info */
  g_dispatch[20].fn = HtsOpNotImplemented; /* read_contour_xld_arc_info */
  g_dispatch[21].fn = HtsOpNotImplemented; /* write_contour_xld_arc_info */
  g_dispatch[22].fn = HtsOpNotImplemented; /* read_world_file */
  g_dispatch[23].fn = HtsOpNotImplemented; /* gen_parallel_contour_xld */
  g_dispatch[25].fn = HtsOpNotImplemented; /* dist_rectangle2_contour_points_xld */
  g_dispatch[26].fn = HtsOpNotImplemented; /* fit_rectangle2_contour_xld */
  g_dispatch[27].fn = HtsOpNotImplemented; /* segment_contour_attrib_xld */
  g_dispatch[28].fn = HtsOpNotImplemented; /* segment_contours_xld */
  g_dispatch[29].fn = HtsOpNotImplemented; /* fit_circle_contour_xld */
  g_dispatch[30].fn = HtsOpNotImplemented; /* fit_line_contour_xld */
  g_dispatch[31].fn = HtsOpNotImplemented; /* dist_ellipse_contour_points_xld */
  g_dispatch[32].fn = HtsOpNotImplemented; /* dist_ellipse_contour_xld */
  g_dispatch[33].fn = HtsOpNotImplemented; /* fit_ellipse_contour_xld */
  g_dispatch[35].fn = HtsOpNotImplemented; /* gen_ellipse_contour_xld */
  g_dispatch[36].fn = HtsOpNotImplemented; /* add_noise_white_contour_xld */
  g_dispatch[37].fn = HtsOpNotImplemented; /* combine_roads_xld */
  g_dispatch[38].fn = HtsOpNotImplemented; /* max_parallels_xld */
  g_dispatch[39].fn = HtsOpNotImplemented; /* mod_parallels_xld */
  g_dispatch[40].fn = HtsOpNotImplemented; /* info_parallels_xld */
  g_dispatch[41].fn = HtsOpNotImplemented; /* get_parallels_xld */
  g_dispatch[42].fn = HtsOpNotImplemented; /* gen_parallels_xld */
  g_dispatch[43].fn = HtsOpNotImplemented; /* get_lines_xld */
  g_dispatch[44].fn = HtsOpNotImplemented; /* get_polygon_xld */
  g_dispatch[45].fn = HtsOpNotImplemented; /* gen_polygons_xld */
  g_dispatch[46].fn = HtsOpNotImplemented; /* split_contours_xld */
  g_dispatch[47].fn = HtsOpNotImplemented; /* projective_trans_contour_xld */
  g_dispatch[48].fn = HtsOpNotImplemented; /* affine_trans_polygon_xld */
  g_dispatch[51].fn = HtsOpNotImplemented; /* clip_end_points_contours_xld */
  g_dispatch[52].fn = HtsOpNotImplemented; /* clip_contours_xld */
  g_dispatch[53].fn = HtsOpNotImplemented; /* local_max_contours_xld */
  g_dispatch[54].fn = HtsOpNotImplemented; /* union_straight_contours_histo_xld */
  g_dispatch[55].fn = HtsOpNotImplemented; /* union_straight_contours_xld */
  g_dispatch[56].fn = HtsOpNotImplemented; /* union_collinear_contours_ext_xld */
  g_dispatch[57].fn = HtsOpUnionCollinearContoursXld; g_dispatch[57].status = 1;
  g_dispatch[58].fn = HtsOpNotImplemented; /* union_adjacent_contours_xld */
  g_dispatch[59].fn = HtsOpNotImplemented; /* select_contours_xld */
  g_dispatch[60].fn = HtsOpNotImplemented; /* get_regress_params_xld */
  g_dispatch[61].fn = HtsOpNotImplemented; /* regress_contours_xld */
  g_dispatch[62].fn = HtsOpNotImplemented; /* get_contour_angle_xld */
  g_dispatch[63].fn = HtsOpNotImplemented; /* smooth_contours_xld */
  g_dispatch[64].fn = HtsOpNotImplemented; /* contour_point_num_xld */
  g_dispatch[65].fn = HtsOpNotImplemented; /* query_contour_global_attribs_xld */
  g_dispatch[66].fn = HtsOpNotImplemented; /* get_contour_global_attrib_xld */
  g_dispatch[67].fn = HtsOpNotImplemented; /* query_contour_attribs_xld */
  g_dispatch[68].fn = HtsOpNotImplemented; /* get_contour_attrib_xld */
  g_dispatch[71].fn = HtsOpNotImplemented; /* gen_contour_polygon_rounded_xld */
  g_dispatch[73].fn = HtsOpNotImplemented; /* gen_contours_skeleton_xld */
  g_dispatch[75].fn = HtsOpNotImplemented; /* wiener_filter_ni */
  g_dispatch[76].fn = HtsOpNotImplemented; /* wiener_filter */
  g_dispatch[77].fn = HtsOpNotImplemented; /* gen_psf_motion */
  g_dispatch[78].fn = HtsOpNotImplemented; /* simulate_motion */
  g_dispatch[79].fn = HtsOpNotImplemented; /* gen_psf_defocus */
  g_dispatch[80].fn = HtsOpNotImplemented; /* simulate_defocus */
  g_dispatch[81].fn = HtsOpNotImplemented; /* deserialize_variation_model */
  g_dispatch[82].fn = HtsOpNotImplemented; /* serialize_variation_model */
  g_dispatch[83].fn = HtsOpNotImplemented; /* read_variation_model */
  g_dispatch[84].fn = HtsOpNotImplemented; /* write_variation_model */
  g_dispatch[85].fn = HtsOpNotImplemented; /* get_thresh_images_variation_model */
  g_dispatch[86].fn = HtsOpNotImplemented; /* get_variation_model */
  g_dispatch[87].fn = HtsOpNotImplemented; /* compare_ext_variation_model */
  g_dispatch[88].fn = HtsOpNotImplemented; /* compare_variation_model */
  g_dispatch[89].fn = HtsOpNotImplemented; /* prepare_direct_variation_model */
  g_dispatch[90].fn = HtsOpNotImplemented; /* prepare_variation_model */
  g_dispatch[91].fn = HtsOpNotImplemented; /* train_variation_model */
  g_dispatch[93].fn = HtsOpNotImplemented; /* clear_variation_model */
  g_dispatch[94].fn = HtsOpNotImplemented; /* clear_train_data_variation_model */
  g_dispatch[95].fn = HtsOpNotImplemented; /* create_variation_model */
  g_dispatch[144].fn = HtsOpTupleGenSequence; /* tuple_gen_sequence */
  g_dispatch[217].fn = HtsOpNotImplemented; /* deserialize_tuple */
  g_dispatch[218].fn = HtsOpNotImplemented; /* serialize_tuple */
  g_dispatch[219].fn = HtsOpNotImplemented; /* write_tuple */
  g_dispatch[220].fn = HtsOpNotImplemented; /* read_tuple */
  g_dispatch[221].fn = HtsOpNotImplemented; /* pose_average */
  g_dispatch[222].fn = HtsOpNotImplemented; /* quat_rotate_point_3d */
  g_dispatch[223].fn = HtsOpNotImplemented; /* quat_conjugate */
  g_dispatch[224].fn = HtsOpNotImplemented; /* quat_normalize */
  g_dispatch[225].fn = HtsOpNotImplemented; /* axis_angle_to_quat */
  g_dispatch[226].fn = HtsOpNotImplemented; /* quat_to_pose */
  g_dispatch[230].fn = HtsOpNotImplemented; /* pose_to_quat */
  g_dispatch[231].fn = HtsOpNotImplemented; /* quat_interpolate */
  g_dispatch[233].fn = HtsOpNotImplemented; /* deserialize_hom_mat3d */
  g_dispatch[234].fn = HtsOpNotImplemented; /* serialize_hom_mat3d */
  g_dispatch[235].fn = HtsOpNotImplemented; /* deserialize_hom_mat2d */
  g_dispatch[236].fn = HtsOpNotImplemented; /* serialize_hom_mat2d */
  g_dispatch[237].fn = HtsOpNotImplemented; /* deserialize_quat */
  g_dispatch[238].fn = HtsOpNotImplemented; /* serialize_quat */
  g_dispatch[239].fn = HtsOpNotImplemented; /* projective_trans_hom_point_3d */
  g_dispatch[240].fn = HtsOpNotImplemented; /* projective_trans_point_3d */
  g_dispatch[242].fn = HtsOpNotImplemented; /* vector_to_hom_mat3d */
  g_dispatch[250].fn = HtsOpNotImplemented; /* hom_mat3d_scale */
  g_dispatch[254].fn = HtsOpNotImplemented; /* hom_mat3d_project */
  g_dispatch[255].fn = HtsOpNotImplemented; /* bundle_adjust_mosaic */
  g_dispatch[256].fn = HtsOpNotImplemented; /* proj_match_points_distortion_ransac_guided */
  g_dispatch[257].fn = HtsOpNotImplemented; /* proj_match_points_distortion_ransac */
  g_dispatch[258].fn = HtsOpNotImplemented; /* proj_match_points_ransac_guided */
  g_dispatch[259].fn = HtsOpNotImplemented; /* proj_match_points_ransac */
  g_dispatch[260].fn = HtsOpNotImplemented; /* vector_to_proj_hom_mat2d_distortion */
  g_dispatch[261].fn = HtsOpNotImplemented; /* hom_vector_to_proj_hom_mat2d */
  g_dispatch[262].fn = HtsOpNotImplemented; /* vector_to_proj_hom_mat2d */
  g_dispatch[265].fn = HtsOpNotImplemented; /* point_line_to_hom_mat2d */
  g_dispatch[267].fn = HtsOpNotImplemented; /* vector_to_similarity */
  g_dispatch[268].fn = HtsOpNotImplemented; /* vector_to_aniso */
  g_dispatch[269].fn = HtsOpNotImplemented; /* vector_to_hom_mat2d */
  g_dispatch[278].fn = HtsOpNotImplemented; /* hom_mat2d_reflect_local */
  g_dispatch[279].fn = HtsOpNotImplemented; /* hom_mat2d_reflect */
  g_dispatch[280].fn = HtsOpNotImplemented; /* hom_mat2d_slant_local */
  g_dispatch[281].fn = HtsOpNotImplemented; /* hom_mat2d_slant */
  g_dispatch[290].fn = HtsOpNotImplemented; /* clear_scattered_data_interpolator */
  g_dispatch[291].fn = HtsOpNotImplemented; /* interpolate_scattered_data */
  g_dispatch[292].fn = HtsOpNotImplemented; /* create_scattered_data_interpolator */
  g_dispatch[293].fn = HtsOpNotImplemented; /* interpolate_scattered_data_points_to_image */
  g_dispatch[294].fn = HtsOpNotImplemented; /* interpolate_scattered_data_image */
  g_dispatch[295].fn = HtsOpNotImplemented; /* get_system_time */
  g_dispatch[296].fn = HtsOpNotImplemented; /* get_compute_device_param */
  g_dispatch[297].fn = HtsOpNotImplemented; /* set_compute_device_param */
  g_dispatch[299].fn = HtsOpNotImplemented; /* release_compute_device */
  g_dispatch[301].fn = HtsOpNotImplemented; /* deactivate_compute_device */
  g_dispatch[302].fn = HtsOpNotImplemented; /* activate_compute_device */
  g_dispatch[303].fn = HtsOpNotImplemented; /* init_compute_device */
  g_dispatch[304].fn = HtsOpNotImplemented; /* open_compute_device */
  g_dispatch[305].fn = HtsOpNotImplemented; /* get_compute_device_info */
  g_dispatch[306].fn = HtsOpNotImplemented; /* query_available_compute_devices */
  g_dispatch[307].fn = HtsOpNotImplemented; /* clear_serial */
  g_dispatch[308].fn = HtsOpNotImplemented; /* write_serial */
  g_dispatch[309].fn = HtsOpNotImplemented; /* read_serial */
  g_dispatch[310].fn = HtsOpNotImplemented; /* get_serial_param */
  g_dispatch[311].fn = HtsOpNotImplemented; /* set_serial_param */
  g_dispatch[313].fn = HtsOpNotImplemented; /* close_serial */
  g_dispatch[314].fn = HtsOpNotImplemented; /* open_serial */
  g_dispatch[316].fn = HtsOpNotImplemented; /* system_call */
  g_dispatch[321].fn = HtsOpNotImplemented; /* get_check */
  g_dispatch[324].fn = HtsOpNotImplemented; /* count_relation */
  g_dispatch[325].fn = HtsOpNotImplemented; /* receive_image */
  g_dispatch[326].fn = HtsOpNotImplemented; /* send_image */
  g_dispatch[327].fn = HtsOpNotImplemented; /* receive_region */
  g_dispatch[328].fn = HtsOpNotImplemented; /* send_region */
  g_dispatch[329].fn = HtsOpNotImplemented; /* receive_xld */
  g_dispatch[330].fn = HtsOpNotImplemented; /* send_xld */
  g_dispatch[331].fn = HtsOpNotImplemented; /* receive_tuple */
  g_dispatch[332].fn = HtsOpNotImplemented; /* send_tuple */
  g_dispatch[333].fn = HtsOpNotImplemented; /* receive_data */
  g_dispatch[334].fn = HtsOpNotImplemented; /* send_data */
  g_dispatch[335].fn = HtsOpNotImplemented; /* get_socket_param */
  g_dispatch[336].fn = HtsOpNotImplemented; /* set_socket_param */
  g_dispatch[337].fn = HtsOpNotImplemented; /* get_next_socket_data_type */
  g_dispatch[338].fn = HtsOpNotImplemented; /* get_socket_descriptor */
  g_dispatch[340].fn = HtsOpNotImplemented; /* close_socket */
  g_dispatch[341].fn = HtsOpNotImplemented; /* socket_accept_connect */
  g_dispatch[342].fn = HtsOpNotImplemented; /* open_socket_connect */
  g_dispatch[343].fn = HtsOpNotImplemented; /* open_socket_accept */
  g_dispatch[345].fn = HtsOpNotImplemented; /* get_modules */
  g_dispatch[346].fn = HtsOpNotImplemented; /* binocular_distance_ms */
  g_dispatch[347].fn = HtsOpNotImplemented; /* binocular_disparity_ms */
  g_dispatch[348].fn = HtsOpNotImplemented; /* binocular_distance_mg */
  g_dispatch[349].fn = HtsOpNotImplemented; /* binocular_disparity_mg */
  g_dispatch[350].fn = HtsOpNotImplemented; /* reconst3d_from_fundamental_matrix */
  g_dispatch[351].fn = HtsOpNotImplemented; /* gen_binocular_proj_rectification */
  g_dispatch[352].fn = HtsOpNotImplemented; /* vector_to_fundamental_matrix_distortion */
  g_dispatch[353].fn = HtsOpNotImplemented; /* rel_pose_to_fundamental_matrix */
  g_dispatch[354].fn = HtsOpNotImplemented; /* essential_to_fundamental_matrix */
  g_dispatch[355].fn = HtsOpNotImplemented; /* vector_to_rel_pose */
  g_dispatch[356].fn = HtsOpNotImplemented; /* vector_to_essential_matrix */
  g_dispatch[357].fn = HtsOpNotImplemented; /* vector_to_fundamental_matrix */
  g_dispatch[358].fn = HtsOpNotImplemented; /* match_fundamental_matrix_distortion_ransac */
  g_dispatch[359].fn = HtsOpNotImplemented; /* match_rel_pose_ransac */
  g_dispatch[360].fn = HtsOpNotImplemented; /* match_essential_matrix_ransac */
  g_dispatch[361].fn = HtsOpNotImplemented; /* match_fundamental_matrix_ransac */
  g_dispatch[362].fn = HtsOpNotImplemented; /* binocular_distance */
  g_dispatch[363].fn = HtsOpNotImplemented; /* binocular_disparity */
  g_dispatch[364].fn = HtsOpNotImplemented; /* intersect_lines_of_sight */
  g_dispatch[365].fn = HtsOpNotImplemented; /* disparity_image_to_xyz */
  g_dispatch[366].fn = HtsOpNotImplemented; /* disparity_to_point_3d */
  g_dispatch[367].fn = HtsOpNotImplemented; /* disparity_to_distance */
  g_dispatch[368].fn = HtsOpNotImplemented; /* distance_to_disparity */
  g_dispatch[369].fn = HtsOpNotImplemented; /* gen_binocular_rectification_map */
  g_dispatch[370].fn = HtsOpNotImplemented; /* binocular_calibration */
  g_dispatch[371].fn = HtsOpNotImplemented; /* query_spy */
  g_dispatch[372].fn = HtsOpNotImplemented; /* set_spy */
  g_dispatch[373].fn = HtsOpNotImplemented; /* get_spy */
  g_dispatch[374].fn = HtsOpNotImplemented; /* read_sheet_of_light_model */
  g_dispatch[375].fn = HtsOpNotImplemented; /* write_sheet_of_light_model */
  g_dispatch[376].fn = HtsOpNotImplemented; /* deserialize_sheet_of_light_model */
  g_dispatch[377].fn = HtsOpNotImplemented; /* serialize_sheet_of_light_model */
  g_dispatch[378].fn = HtsOpNotImplemented; /* create_sheet_of_light_calib_object */
  g_dispatch[379].fn = HtsOpNotImplemented; /* calibrate_sheet_of_light */
  g_dispatch[380].fn = HtsOpNotImplemented; /* get_sheet_of_light_result_object_model_3d */
  g_dispatch[381].fn = HtsOpNotImplemented; /* get_sheet_of_light_result */
  g_dispatch[382].fn = HtsOpNotImplemented; /* apply_sheet_of_light_calibration */
  g_dispatch[383].fn = HtsOpNotImplemented; /* set_profile_sheet_of_light */
  g_dispatch[384].fn = HtsOpNotImplemented; /* measure_profile_sheet_of_light */
  g_dispatch[385].fn = HtsOpNotImplemented; /* set_sheet_of_light_param */
  g_dispatch[386].fn = HtsOpNotImplemented; /* get_sheet_of_light_param */
  g_dispatch[387].fn = HtsOpNotImplemented; /* query_sheet_of_light_params */
  g_dispatch[388].fn = HtsOpNotImplemented; /* reset_sheet_of_light_model */
  g_dispatch[390].fn = HtsOpNotImplemented; /* clear_sheet_of_light_model */
  g_dispatch[391].fn = HtsOpNotImplemented; /* create_sheet_of_light_model */
  g_dispatch[392].fn = HtsOpNotImplemented; /* shade_height_field */
  g_dispatch[393].fn = HtsOpNotImplemented; /* estimate_al_am */
  g_dispatch[394].fn = HtsOpNotImplemented; /* estimate_sl_al_zc */
  g_dispatch[395].fn = HtsOpNotImplemented; /* estimate_sl_al_lr */
  g_dispatch[396].fn = HtsOpNotImplemented; /* estimate_tilt_zc */
  g_dispatch[397].fn = HtsOpNotImplemented; /* estimate_tilt_lr */
  g_dispatch[398].fn = HtsOpNotImplemented; /* reconstruct_height_field_from_gradient */
  g_dispatch[399].fn = HtsOpNotImplemented; /* photometric_stereo */
  g_dispatch[400].fn = HtsOpNotImplemented; /* sfs_pentland */
  g_dispatch[401].fn = HtsOpNotImplemented; /* sfs_orig_lr */
  g_dispatch[402].fn = HtsOpNotImplemented; /* sfs_mod_lr */
  g_dispatch[403].fn = HtsOpNotImplemented; /* receive_serialized_item */
  g_dispatch[404].fn = HtsOpNotImplemented; /* send_serialized_item */
  g_dispatch[405].fn = HtsOpNotImplemented; /* fwrite_serialized_item */
  g_dispatch[406].fn = HtsOpNotImplemented; /* fread_serialized_item */
  g_dispatch[408].fn = HtsOpNotImplemented; /* clear_serialized_item */
  g_dispatch[409].fn = HtsOpNotImplemented; /* get_serialized_item_ptr */
  g_dispatch[410].fn = HtsOpNotImplemented; /* create_serialized_item_ptr */
  g_dispatch[411].fn = HtsOpNotImplemented; /* fit_primitives_object_model_3d */
  g_dispatch[412].fn = HtsOpNotImplemented; /* segment_object_model_3d */
  g_dispatch[414].fn = HtsOpNotImplemented; /* clear_text_result */
  g_dispatch[415].fn = HtsOpNotImplemented; /* get_text_object */
  g_dispatch[416].fn = HtsOpNotImplemented; /* get_text_result */
  g_dispatch[417].fn = HtsOpNotImplemented; /* find_text */
  g_dispatch[418].fn = HtsOpNotImplemented; /* get_text_model_param */
  g_dispatch[419].fn = HtsOpNotImplemented; /* set_text_model_param */
  g_dispatch[421].fn = HtsOpNotImplemented; /* clear_text_model */
  g_dispatch[422].fn = HtsOpNotImplemented; /* create_text_model_reader */
  g_dispatch[423].fn = HtsOpNotImplemented; /* create_text_model */
  g_dispatch[424].fn = HtsOpNotImplemented; /* select_characters */
  g_dispatch[425].fn = HtsOpNotImplemented; /* segment_characters */
  g_dispatch[426].fn = HtsOpNotImplemented; /* text_line_slant */
  g_dispatch[427].fn = HtsOpNotImplemented; /* text_line_orientation */
  g_dispatch[428].fn = HtsOpNotImplemented; /* classify_image_class_lut */
  g_dispatch[429].fn = HtsOpNotImplemented; /* classify_image_class_knn */
  g_dispatch[430].fn = HtsOpNotImplemented; /* add_samples_image_class_knn */
  g_dispatch[431].fn = HtsOpNotImplemented; /* classify_image_class_gmm */
  g_dispatch[432].fn = HtsOpNotImplemented; /* add_samples_image_class_gmm */
  g_dispatch[433].fn = HtsOpNotImplemented; /* classify_image_class_svm */
  g_dispatch[434].fn = HtsOpNotImplemented; /* add_samples_image_class_svm */
  g_dispatch[435].fn = HtsOpNotImplemented; /* classify_image_class_mlp */
  g_dispatch[436].fn = HtsOpNotImplemented; /* add_samples_image_class_mlp */
  g_dispatch[437].fn = HtsOpNotImplemented; /* learn_ndim_norm */
  g_dispatch[438].fn = HtsOpNotImplemented; /* learn_ndim_box */
  g_dispatch[439].fn = HtsOpNotImplemented; /* class_ndim_box */
  g_dispatch[440].fn = HtsOpNotImplemented; /* class_ndim_norm */
  g_dispatch[441].fn = HtsOpNotImplemented; /* class_2dim_sup */
  g_dispatch[442].fn = HtsOpNotImplemented; /* class_2dim_unsup */
  g_dispatch[443].fn = HtsOpNotImplemented; /* check_difference */
  g_dispatch[444].fn  = HtsOpCharThreshold;
  g_dispatch[445].fn = HtsOpNotImplemented; /* label_to_region */
  g_dispatch[446].fn = HtsOpNotImplemented; /* nonmax_suppression_amp */
  g_dispatch[447].fn = HtsOpNotImplemented; /* nonmax_suppression_dir */
  g_dispatch[448].fn  = HtsOpHysteresisThreshold;
  g_dispatch[450].fn = HtsOpNotImplemented; /* local_threshold */
  g_dispatch[451].fn  = HtsOpVarThreshold;  /* var_threshold */
  g_dispatch[454].fn = HtsOpThresholdSubPix; g_dispatch[454].status = 1;
  g_dispatch[455].fn = HtsOpNotImplemented; /* regiongrowing_n */
  g_dispatch[456].fn  = HtsOpRegionGrowing;  /* regiongrowing */
  g_dispatch[457].fn = HtsOpNotImplemented; /* regiongrowing_mean */
  g_dispatch[458].fn = HtsOpNotImplemented; /* pouring */
  g_dispatch[459].fn = HtsOpNotImplemented; /* watersheds_threshold */
  g_dispatch[460].fn = HtsOpNotImplemented; /* watersheds */
  g_dispatch[461].fn  = HtsOpZeroCrossing;  /* zero_crossing */
  g_dispatch[462].fn = HtsOpNotImplemented; /* zero_crossing_sub_pix */
  g_dispatch[463].fn  = HtsOpDualThreshold;
  g_dispatch[464].fn  = HtsOpExpandLine;  /* expand_line */
  g_dispatch[465].fn  = HtsOpLocalMin;
  g_dispatch[466].fn  = HtsOpLowlands;
  g_dispatch[467].fn  = HtsOpLowlandsCenter;
  g_dispatch[468].fn  = HtsOpLocalMax;
  g_dispatch[469].fn  = HtsOpPlateaus;
  g_dispatch[470].fn  = HtsOpPlateausCenter;
  g_dispatch[471].fn  = HtsOpHistoToThresh;
  g_dispatch[473].fn  = HtsOpBinThreshold;
  g_dispatch[474].fn = HtsOpNotImplemented; /* fast_threshold */
  g_dispatch[475].fn = HtsOpNotImplemented; /* polar_trans_region_inv */
  g_dispatch[476].fn = HtsOpNotImplemented; /* polar_trans_region */
  g_dispatch[477].fn = HtsOpNotImplemented; /* merge_regions_line_scan */
  g_dispatch[478].fn = HtsOpNotImplemented; /* partition_rectangle */
  g_dispatch[479].fn = HtsOpNotImplemented; /* partition_dynamic */
  g_dispatch[480].fn = HtsOpNotImplemented; /* region_to_label */
  g_dispatch[481].fn = HtsOpNotImplemented; /* region_to_bin */
  g_dispatch[484].fn = HtsOpNotImplemented; /* closest_point_transform */
  g_dispatch[485].fn = HtsOpNotImplemented; /* distance_transform */
  g_dispatch[486].fn = HtsOpNotImplemented; /* skeleton */
  g_dispatch[487].fn = HtsOpNotImplemented; /* projective_trans_region */
  g_dispatch[492].fn = HtsOpNotImplemented; /* junctions_skeleton */
  g_dispatch[494].fn = HtsOpNotImplemented; /* interjacent */
  g_dispatch[498].fn = HtsOpNotImplemented; /* clip_region_rel */
  g_dispatch[500].fn = HtsOpNotImplemented; /* rank_region */
  g_dispatch[502].fn = HtsOpNotImplemented; /* symm_difference */
  g_dispatch[505].fn = HtsOpNotImplemented; /* background_seg */
  g_dispatch[506].fn = HtsOpNotImplemented; /* hamming_change_region */
  g_dispatch[507].fn = HtsOpNotImplemented; /* remove_noise_region */
  g_dispatch[509].fn = HtsOpNotImplemented; /* expand_gray */
  g_dispatch[510].fn = HtsOpNotImplemented; /* expand_gray_ref */
  g_dispatch[511].fn = HtsOpNotImplemented; /* split_skeleton_lines */
  g_dispatch[512].fn = HtsOpNotImplemented; /* split_skeleton_region */
  g_dispatch[513].fn = HtsOpNotImplemented; /* gen_region_histo */
  g_dispatch[514].fn = HtsOpNotImplemented; /* eliminate_runs */
  g_dispatch[515].fn = HtsOpNotImplemented; /* surface_normals_object_model_3d */
  g_dispatch[516].fn = HtsOpNotImplemented; /* smooth_object_model_3d */
  g_dispatch[517].fn = HtsOpNotImplemented; /* triangulate_object_model_3d */
  g_dispatch[519].fn = HtsOpNotImplemented; /* clear_stereo_model */
  g_dispatch[520].fn = HtsOpNotImplemented; /* reconstruct_points_stereo */
  g_dispatch[521].fn = HtsOpNotImplemented; /* reconstruct_surface_stereo */
  g_dispatch[522].fn = HtsOpNotImplemented; /* get_stereo_model_object */
  g_dispatch[523].fn = HtsOpNotImplemented; /* get_stereo_model_image_pairs */
  g_dispatch[524].fn = HtsOpNotImplemented; /* set_stereo_model_image_pairs */
  g_dispatch[525].fn = HtsOpNotImplemented; /* get_stereo_model_param */
  g_dispatch[526].fn = HtsOpNotImplemented; /* set_stereo_model_param */
  g_dispatch[527].fn = HtsOpNotImplemented; /* create_stereo_model */
  g_dispatch[543].fn = HtsOpNotImplemented; /* clear_condition */
  g_dispatch[544].fn = HtsOpNotImplemented; /* broadcast_condition */
  g_dispatch[545].fn = HtsOpNotImplemented; /* signal_condition */
  g_dispatch[546].fn = HtsOpNotImplemented; /* timed_wait_condition */
  g_dispatch[547].fn = HtsOpNotImplemented; /* wait_condition */
  g_dispatch[548].fn = HtsOpNotImplemented; /* create_condition */
  g_dispatch[550].fn = HtsOpNotImplemented; /* clear_barrier */
  g_dispatch[551].fn = HtsOpNotImplemented; /* wait_barrier */
  g_dispatch[552].fn = HtsOpNotImplemented; /* create_barrier */
  g_dispatch[565].fn = HtsOpNotImplemented; /* get_threading_attrib */
  g_dispatch[566].fn = HtsOpNotImplemented; /* set_aop_info */
  g_dispatch[567].fn = HtsOpNotImplemented; /* get_aop_info */
  g_dispatch[568].fn = HtsOpNotImplemented; /* query_aop_info */
  g_dispatch[569].fn = HtsOpNotImplemented; /* optimize_aop */
  g_dispatch[570].fn = HtsOpNotImplemented; /* write_aop_knowledge */
  g_dispatch[571].fn = HtsOpNotImplemented; /* read_aop_knowledge */
  g_dispatch[572].fn = HtsOpNotImplemented; /* test_access */
  g_dispatch[573].fn = HtsOpNotImplemented; /* obj_diff */
  g_dispatch[575].fn = HtsOpNotImplemented; /* paint_xld */
  g_dispatch[579].fn = HtsOpNotImplemented; /* paint_gray */
  g_dispatch[580].fn = HtsOpNotImplemented; /* overpaint_gray */
  g_dispatch[581].fn = HtsOpNotImplemented; /* integer_to_obj */
  g_dispatch[589].fn = HtsOpNotImplemented; /* test_subset_region */
  g_dispatch[590].fn = HtsOpNotImplemented; /* test_equal_region */
  g_dispatch[591].fn = HtsOpNotImplemented; /* test_equal_obj */
  g_dispatch[593].fn = HtsOpNotImplemented; /* get_channel_info */
  g_dispatch[595].fn = HtsOpNotImplemented; /* gen_image_interleaved */
  g_dispatch[596].fn = HtsOpNotImplemented; /* gen_region_polygon_xld */
  g_dispatch[599].fn = HtsOpNotImplemented; /* gen_region_polygon */
  g_dispatch[604].fn = HtsOpNotImplemented; /* gen_random_region */
  g_dispatch[605].fn = HtsOpGenImage3;        /* gen_image3 */
  g_dispatch[606].fn = HtsOpGenImage1;        /* gen_image1 */
  g_dispatch[608].fn = HtsOpNotImplemented; /* gen_ellipse_sector */
  g_dispatch[610].fn = HtsOpNotImplemented; /* gen_circle_sector */
  g_dispatch[613].fn = HtsOpNotImplemented; /* gen_grid_region */
  g_dispatch[614].fn = HtsOpNotImplemented; /* gen_random_regions */
  g_dispatch[615].fn = HtsOpNotImplemented; /* gen_region_hline */
  g_dispatch[619].fn = HtsOpNotImplemented; /* gen_image_gray_ramp */
  g_dispatch[620].fn = HtsOpNotImplemented; /* gen_image3_extern */
  g_dispatch[621].fn = HtsOpNotImplemented; /* gen_image1_extern */
  g_dispatch[622].fn = HtsOpNotImplemented; /* gen_image1_rect */
  g_dispatch[623].fn = HtsOpNotImplemented; /* get_image_pointer1_rect */
  g_dispatch[629].fn = HtsOpNotImplemented; /* get_grayval_interpolated */
  g_dispatch[631].fn = HtsOpNotImplemented; /* get_region_thickness */
  g_dispatch[632].fn = HtsOpNotImplemented; /* get_region_polygon */
  g_dispatch[634].fn = HtsOpNotImplemented; /* get_region_contour */
  g_dispatch[636].fn = HtsOpNotImplemented; /* get_region_chain */
  g_dispatch[637].fn = HtsOpNotImplemented; /* get_region_convex */
  g_dispatch[638].fn = HtsOpNotImplemented; /* do_ocv_simple */
  g_dispatch[639].fn = HtsOpNotImplemented; /* traind_ocv_proj */
  g_dispatch[640].fn = HtsOpNotImplemented; /* deserialize_ocv */
  g_dispatch[641].fn = HtsOpNotImplemented; /* serialize_ocv */
  g_dispatch[642].fn = HtsOpNotImplemented; /* read_ocv */
  g_dispatch[643].fn = HtsOpNotImplemented; /* write_ocv */
  g_dispatch[645].fn = HtsOpNotImplemented; /* close_ocv */
  g_dispatch[646].fn = HtsOpNotImplemented; /* create_ocv_proj */
  g_dispatch[647].fn = HtsOpNotImplemented; /* do_ocr_word_knn */
  g_dispatch[648].fn = HtsOpNotImplemented; /* deserialize_ocr_class_knn */
  g_dispatch[649].fn = HtsOpNotImplemented; /* serialize_ocr_class_knn */
  g_dispatch[650].fn = HtsOpNotImplemented; /* read_ocr_class_knn */
  g_dispatch[651].fn = HtsOpNotImplemented; /* write_ocr_class_knn */
  g_dispatch[653].fn = HtsOpNotImplemented; /* clear_ocr_class_knn */
  g_dispatch[654].fn = HtsOpNotImplemented; /* create_ocr_class_knn */
  g_dispatch[655].fn = HtsOpNotImplemented; /* trainf_ocr_class_knn */
  g_dispatch[656].fn = HtsOpNotImplemented; /* get_features_ocr_class_knn */
  g_dispatch[657].fn = HtsOpNotImplemented; /* get_params_ocr_class_knn */
  g_dispatch[658].fn = HtsOpNotImplemented; /* do_ocr_multi_class_knn */
  g_dispatch[659].fn = HtsOpNotImplemented; /* do_ocr_single_class_knn */
  g_dispatch[660].fn = HtsOpNotImplemented; /* select_feature_set_trainf_knn */
  g_dispatch[661].fn = HtsOpNotImplemented; /* select_feature_set_trainf_mlp_protected */
  g_dispatch[662].fn = HtsOpNotImplemented; /* select_feature_set_trainf_mlp */
  g_dispatch[663].fn = HtsOpNotImplemented; /* select_feature_set_trainf_svm_protected */
  g_dispatch[664].fn = HtsOpNotImplemented; /* select_feature_set_trainf_svm */
  g_dispatch[666].fn = HtsOpNotImplemented; /* clear_lexicon */
  g_dispatch[667].fn = HtsOpNotImplemented; /* suggest_lexicon */
  g_dispatch[668].fn = HtsOpNotImplemented; /* lookup_lexicon */
  g_dispatch[669].fn = HtsOpNotImplemented; /* inspect_lexicon */
  g_dispatch[670].fn = HtsOpNotImplemented; /* import_lexicon */
  g_dispatch[671].fn = HtsOpNotImplemented; /* create_lexicon */
  g_dispatch[673].fn = HtsOpNotImplemented; /* clear_ocr_class_svm */
  g_dispatch[674].fn = HtsOpNotImplemented; /* deserialize_ocr_class_svm */
  g_dispatch[675].fn = HtsOpNotImplemented; /* serialize_ocr_class_svm */
  g_dispatch[676].fn = HtsOpNotImplemented; /* read_ocr_class_svm */
  g_dispatch[677].fn = HtsOpNotImplemented; /* write_ocr_class_svm */
  g_dispatch[678].fn = HtsOpNotImplemented; /* get_features_ocr_class_svm */
  g_dispatch[679].fn = HtsOpNotImplemented; /* do_ocr_word_svm */
  g_dispatch[680].fn = HtsOpNotImplemented; /* do_ocr_multi_class_svm */
  g_dispatch[681].fn = HtsOpNotImplemented; /* do_ocr_single_class_svm */
  g_dispatch[682].fn = HtsOpNotImplemented; /* reduce_ocr_class_svm */
  g_dispatch[683].fn = HtsOpNotImplemented; /* trainf_ocr_class_svm_protected */
  g_dispatch[684].fn = HtsOpNotImplemented; /* trainf_ocr_class_svm */
  g_dispatch[685].fn = HtsOpNotImplemented; /* get_prep_info_ocr_class_svm */
  g_dispatch[686].fn = HtsOpNotImplemented; /* get_support_vector_num_ocr_class_svm */
  g_dispatch[687].fn = HtsOpNotImplemented; /* get_support_vector_ocr_class_svm */
  g_dispatch[688].fn = HtsOpNotImplemented; /* get_params_ocr_class_svm */
  g_dispatch[689].fn = HtsOpNotImplemented; /* create_ocr_class_svm */
  g_dispatch[691].fn = HtsOpNotImplemented; /* clear_ocr_class_mlp */
  g_dispatch[692].fn = HtsOpNotImplemented; /* deserialize_ocr_class_mlp */
  g_dispatch[693].fn = HtsOpNotImplemented; /* serialize_ocr_class_mlp */
  g_dispatch[694].fn = HtsOpNotImplemented; /* read_ocr_class_mlp */
  g_dispatch[695].fn = HtsOpNotImplemented; /* write_ocr_class_mlp */
  g_dispatch[696].fn = HtsOpNotImplemented; /* get_features_ocr_class_mlp */
  g_dispatch[697].fn = HtsOpNotImplemented; /* do_ocr_word_mlp */
  g_dispatch[698].fn = HtsOpNotImplemented; /* do_ocr_multi_class_mlp */
  g_dispatch[699].fn = HtsOpNotImplemented; /* do_ocr_single_class_mlp */
  g_dispatch[700].fn = HtsOpNotImplemented; /* trainf_ocr_class_mlp_protected */
  g_dispatch[701].fn = HtsOpNotImplemented; /* trainf_ocr_class_mlp */
  g_dispatch[702].fn = HtsOpNotImplemented; /* get_prep_info_ocr_class_mlp */
  g_dispatch[703].fn = HtsOpNotImplemented; /* get_rejection_params_ocr_class_mlp */
  g_dispatch[704].fn = HtsOpNotImplemented; /* set_rejection_params_ocr_class_mlp */
  g_dispatch[705].fn = HtsOpNotImplemented; /* get_regularization_params_ocr_class_mlp */
  g_dispatch[706].fn = HtsOpNotImplemented; /* set_regularization_params_ocr_class_mlp */
  g_dispatch[707].fn = HtsOpNotImplemented; /* get_params_ocr_class_mlp */
  g_dispatch[708].fn = HtsOpNotImplemented; /* create_ocr_class_mlp */
  g_dispatch[709].fn = HtsOpNotImplemented; /* serialize_ocr */
  g_dispatch[710].fn = HtsOpNotImplemented; /* deserialize_ocr */
  g_dispatch[711].fn = HtsOpNotImplemented; /* write_ocr */
  g_dispatch[712].fn = HtsOpNotImplemented; /* read_ocr */
  g_dispatch[713].fn = HtsOpNotImplemented; /* do_ocr_single */
  g_dispatch[714].fn = HtsOpNotImplemented; /* do_ocr_multi */
  g_dispatch[715].fn = HtsOpNotImplemented; /* info_ocr_class_box */
  g_dispatch[716].fn = HtsOpNotImplemented; /* create_ocr_class_box */
  g_dispatch[717].fn = HtsOpNotImplemented; /* traind_ocr_class_box */
  g_dispatch[718].fn = HtsOpNotImplemented; /* trainf_ocr_class_box */
  g_dispatch[719].fn = HtsOpNotImplemented; /* protect_ocr_trainf */
  g_dispatch[720].fn = HtsOpNotImplemented; /* write_ocr_trainf */
  g_dispatch[721].fn = HtsOpNotImplemented; /* ocr_change_char */
  g_dispatch[722].fn = HtsOpNotImplemented; /* close_ocr */
  g_dispatch[725].fn = HtsOpNotImplemented; /* testd_ocr_class_box */
  g_dispatch[726].fn = HtsOpNotImplemented; /* crop_domain_rel */
  g_dispatch[727].fn = HtsOpNotImplemented; /* ocr_get_features */
  g_dispatch[728].fn = HtsOpNotImplemented; /* concat_ocr_trainf */
  g_dispatch[729].fn = HtsOpNotImplemented; /* write_ocr_trainf_image */
  g_dispatch[730].fn = HtsOpNotImplemented; /* append_ocr_trainf */
  g_dispatch[731].fn = HtsOpNotImplemented; /* read_ocr_trainf_names_protected */
  g_dispatch[732].fn = HtsOpNotImplemented; /* read_ocr_trainf_names */
  g_dispatch[733].fn = HtsOpNotImplemented; /* read_ocr_trainf_select */
  g_dispatch[734].fn = HtsOpNotImplemented; /* read_ocr_trainf */
  g_dispatch[735].fn = HtsOpNotImplemented; /* pruning */
  g_dispatch[737].fn = HtsOpNotImplemented; /* fitting */
  g_dispatch[738].fn = HtsOpNotImplemented; /* gen_struct_elements */
  g_dispatch[740].fn = HtsOpNotImplemented; /* thinning_seq */
  g_dispatch[741].fn = HtsOpNotImplemented; /* thinning_golay */
  g_dispatch[742].fn = HtsOpNotImplemented; /* thinning */
  g_dispatch[743].fn = HtsOpNotImplemented; /* thickening_seq */
  g_dispatch[744].fn = HtsOpNotImplemented; /* thickening_golay */
  g_dispatch[745].fn = HtsOpNotImplemented; /* thickening */
  g_dispatch[746].fn = HtsOpNotImplemented; /* hit_or_miss_seq */
  g_dispatch[747].fn = HtsOpNotImplemented; /* hit_or_miss_golay */
  g_dispatch[749].fn = HtsOpNotImplemented; /* golay_elements */
  g_dispatch[750].fn = HtsOpNotImplemented; /* morph_skiz */
  g_dispatch[751].fn = HtsOpNotImplemented; /* morph_skeleton */
  g_dispatch[752].fn = HtsOpNotImplemented; /* morph_hat */
  g_dispatch[760].fn = HtsOpNotImplemented; /* closing_golay */
  g_dispatch[763].fn = HtsOpNotImplemented; /* opening_seg */
  g_dispatch[764].fn = HtsOpNotImplemented; /* opening_golay */
  g_dispatch[768].fn = HtsOpNotImplemented; /* erosion_seq */
  g_dispatch[769].fn = HtsOpNotImplemented; /* erosion_golay */
  g_dispatch[774].fn = HtsOpNotImplemented; /* dilation_seq */
  g_dispatch[775].fn = HtsOpNotImplemented; /* dilation_golay */
  g_dispatch[780].fn = HtsOpNotImplemented; /* gray_bothat */
  g_dispatch[781].fn = HtsOpNotImplemented; /* gray_tophat */
  g_dispatch[784].fn = HtsOpNotImplemented; /* gray_dilation */
  g_dispatch[785].fn = HtsOpNotImplemented; /* gray_erosion */
  g_dispatch[786].fn = HtsOpNotImplemented; /* read_gray_se */
  g_dispatch[787].fn = HtsOpNotImplemented; /* gen_disc_se */
  g_dispatch[788].fn = HtsOpNotImplemented; /* get_metrology_object_model_contour */
  g_dispatch[789].fn = HtsOpNotImplemented; /* get_metrology_object_result_contour */
  g_dispatch[790].fn = HtsOpNotImplemented; /* align_metrology_model */
  g_dispatch[791].fn = HtsOpNotImplemented; /* add_metrology_object_generic */
  g_dispatch[792].fn = HtsOpNotImplemented; /* get_metrology_model_param */
  g_dispatch[793].fn = HtsOpNotImplemented; /* set_metrology_model_param */
  g_dispatch[794].fn = HtsOpNotImplemented; /* deserialize_metrology_model */
  g_dispatch[795].fn = HtsOpNotImplemented; /* serialize_metrology_model */
  g_dispatch[796].fn = HtsOpNotImplemented; /* transform_metrology_object */
  g_dispatch[797].fn = HtsOpNotImplemented; /* write_metrology_model */
  g_dispatch[798].fn = HtsOpNotImplemented; /* read_metrology_model */
  g_dispatch[799].fn = HtsOpNotImplemented; /* copy_metrology_model */
  g_dispatch[800].fn = HtsOpNotImplemented; /* copy_metrology_object */
  g_dispatch[801].fn = HtsOpNotImplemented; /* get_metrology_object_num_instances */
  g_dispatch[805].fn = HtsOpNotImplemented; /* get_metrology_object_indices */
  g_dispatch[806].fn = HtsOpNotImplemented; /* reset_metrology_object_fuzzy_param */
  g_dispatch[807].fn = HtsOpNotImplemented; /* reset_metrology_object_param */
  g_dispatch[808].fn = HtsOpNotImplemented; /* get_metrology_object_fuzzy_param */
  g_dispatch[809].fn = HtsOpNotImplemented; /* get_metrology_object_param */
  g_dispatch[810].fn = HtsOpNotImplemented; /* set_metrology_object_fuzzy_param */
  g_dispatch[811].fn = HtsOpNotImplemented; /* set_metrology_object_param */
  g_dispatch[812].fn = HtsOpNotImplemented; /* add_metrology_object_rectangle2_measure */
  g_dispatch[813].fn = HtsOpNotImplemented; /* add_metrology_object_line_measure */
  g_dispatch[814].fn = HtsOpNotImplemented; /* add_metrology_object_ellipse_measure */
  g_dispatch[818].fn = HtsOpNotImplemented; /* clear_metrology_object */
  g_dispatch[821].fn = HtsOpNotImplemented; /* serialize_measure */
  g_dispatch[822].fn = HtsOpNotImplemented; /* deserialize_measure */
  g_dispatch[823].fn = HtsOpNotImplemented; /* write_measure */
  g_dispatch[824].fn = HtsOpNotImplemented; /* read_measure */
  g_dispatch[825].fn = HtsOpNotImplemented; /* measure_thresh */
  g_dispatch[827].fn = HtsOpNotImplemented; /* close_measure */
  g_dispatch[828].fn = HtsOpNotImplemented; /* measure_projection */
  g_dispatch[829].fn = HtsOpNotImplemented; /* reset_fuzzy_measure */
  g_dispatch[830].fn = HtsOpNotImplemented; /* set_fuzzy_measure_norm_pair */
  g_dispatch[831].fn = HtsOpNotImplemented; /* set_fuzzy_measure */
  g_dispatch[832].fn = HtsOpNotImplemented; /* fuzzy_measure_pairing */
  g_dispatch[833].fn = HtsOpNotImplemented; /* fuzzy_measure_pairs */
  g_dispatch[834].fn = HtsOpNotImplemented; /* fuzzy_measure_pos */
  g_dispatch[835].fn = HtsOpNotImplemented; /* measure_pairs */
  g_dispatch[836].fn = HtsOpNotImplemented; /* measure_pos */
  g_dispatch[837].fn = HtsOpNotImplemented; /* translate_measure */
  g_dispatch[838].fn = HtsOpNotImplemented; /* gen_measure_arc */
  g_dispatch[839].fn = HtsOpNotImplemented; /* gen_measure_rectangle2 */
  g_dispatch[840].fn = HtsOpNotImplemented; /* deserialize_matrix */
  g_dispatch[841].fn = HtsOpNotImplemented; /* serialize_matrix */
  g_dispatch[842].fn = HtsOpNotImplemented; /* read_matrix */
  g_dispatch[843].fn = HtsOpNotImplemented; /* write_matrix */
  g_dispatch[844].fn = HtsOpNotImplemented; /* orthogonal_decompose_matrix */
  g_dispatch[845].fn = HtsOpNotImplemented; /* decompose_matrix */
  g_dispatch[846].fn = HtsOpNotImplemented; /* svd_matrix */
  g_dispatch[847].fn = HtsOpNotImplemented; /* generalized_eigenvalues_general_matrix */
  g_dispatch[848].fn = HtsOpNotImplemented; /* generalized_eigenvalues_symmetric_matrix */
  g_dispatch[849].fn = HtsOpNotImplemented; /* eigenvalues_general_matrix */
  g_dispatch[850].fn = HtsOpNotImplemented; /* eigenvalues_symmetric_matrix */
  g_dispatch[851].fn = HtsOpNotImplemented; /* solve_matrix */
  g_dispatch[852].fn = HtsOpNotImplemented; /* determinant_matrix */
  g_dispatch[853].fn = HtsOpNotImplemented; /* invert_matrix_mod */
  g_dispatch[854].fn = HtsOpNotImplemented; /* invert_matrix */
  g_dispatch[855].fn = HtsOpNotImplemented; /* transpose_matrix_mod */
  g_dispatch[856].fn = HtsOpNotImplemented; /* transpose_matrix */
  g_dispatch[857].fn = HtsOpNotImplemented; /* max_matrix */
  g_dispatch[858].fn = HtsOpNotImplemented; /* min_matrix */
  g_dispatch[859].fn = HtsOpNotImplemented; /* pow_matrix_mod */
  g_dispatch[860].fn = HtsOpNotImplemented; /* pow_matrix */
  g_dispatch[861].fn = HtsOpNotImplemented; /* pow_element_matrix_mod */
  g_dispatch[862].fn = HtsOpNotImplemented; /* pow_element_matrix */
  g_dispatch[863].fn = HtsOpNotImplemented; /* pow_scalar_element_matrix_mod */
  g_dispatch[864].fn = HtsOpNotImplemented; /* pow_scalar_element_matrix */
  g_dispatch[865].fn = HtsOpNotImplemented; /* sqrt_matrix_mod */
  g_dispatch[866].fn = HtsOpNotImplemented; /* sqrt_matrix */
  g_dispatch[867].fn = HtsOpNotImplemented; /* abs_matrix_mod */
  g_dispatch[868].fn = HtsOpNotImplemented; /* abs_matrix */
  g_dispatch[869].fn = HtsOpNotImplemented; /* norm_matrix */
  g_dispatch[870].fn = HtsOpNotImplemented; /* mean_matrix */
  g_dispatch[871].fn = HtsOpNotImplemented; /* sum_matrix */
  g_dispatch[872].fn = HtsOpNotImplemented; /* div_element_matrix_mod */
  g_dispatch[873].fn = HtsOpNotImplemented; /* div_element_matrix */
  g_dispatch[874].fn = HtsOpNotImplemented; /* mult_element_matrix_mod */
  g_dispatch[875].fn = HtsOpNotImplemented; /* mult_element_matrix */
  g_dispatch[876].fn = HtsOpNotImplemented; /* scale_matrix_mod */
  g_dispatch[877].fn = HtsOpNotImplemented; /* scale_matrix */
  g_dispatch[878].fn = HtsOpNotImplemented; /* sub_matrix_mod */
  g_dispatch[879].fn = HtsOpNotImplemented; /* sub_matrix */
  g_dispatch[880].fn = HtsOpNotImplemented; /* add_matrix_mod */
  g_dispatch[881].fn = HtsOpNotImplemented; /* add_matrix */
  g_dispatch[882].fn = HtsOpNotImplemented; /* mult_matrix_mod */
  g_dispatch[883].fn = HtsOpNotImplemented; /* mult_matrix */
  g_dispatch[884].fn = HtsOpNotImplemented; /* get_size_matrix */
  g_dispatch[885].fn = HtsOpNotImplemented; /* repeat_matrix */
  g_dispatch[886].fn = HtsOpNotImplemented; /* copy_matrix */
  g_dispatch[887].fn = HtsOpNotImplemented; /* set_diagonal_matrix */
  g_dispatch[888].fn = HtsOpNotImplemented; /* get_diagonal_matrix */
  g_dispatch[889].fn = HtsOpNotImplemented; /* set_sub_matrix */
  g_dispatch[890].fn = HtsOpNotImplemented; /* get_sub_matrix */
  g_dispatch[891].fn = HtsOpNotImplemented; /* set_full_matrix */
  g_dispatch[892].fn = HtsOpNotImplemented; /* get_full_matrix */
  g_dispatch[893].fn = HtsOpNotImplemented; /* set_value_matrix */
  g_dispatch[894].fn = HtsOpNotImplemented; /* get_value_matrix */
  g_dispatch[896].fn = HtsOpNotImplemented; /* clear_matrix */
  g_dispatch[897].fn = HtsOpNotImplemented; /* create_matrix */
  g_dispatch[899].fn = HtsOpNotImplemented; /* clear_sample_identifier */
  g_dispatch[900].fn = HtsOpNotImplemented; /* deserialize_sample_identifier */
  g_dispatch[901].fn = HtsOpNotImplemented; /* read_sample_identifier */
  g_dispatch[902].fn = HtsOpNotImplemented; /* serialize_sample_identifier */
  g_dispatch[903].fn = HtsOpNotImplemented; /* write_sample_identifier */
  g_dispatch[904].fn = HtsOpNotImplemented; /* apply_sample_identifier */
  g_dispatch[905].fn = HtsOpNotImplemented; /* get_sample_identifier_param */
  g_dispatch[906].fn = HtsOpNotImplemented; /* set_sample_identifier_param */
  g_dispatch[907].fn = HtsOpNotImplemented; /* get_sample_identifier_object_info */
  g_dispatch[908].fn = HtsOpNotImplemented; /* set_sample_identifier_object_info */
  g_dispatch[909].fn = HtsOpNotImplemented; /* remove_sample_identifier_training_data */
  g_dispatch[910].fn = HtsOpNotImplemented; /* remove_sample_identifier_preparation_data */
  g_dispatch[911].fn = HtsOpNotImplemented; /* train_sample_identifier */
  g_dispatch[912].fn = HtsOpNotImplemented; /* add_sample_identifier_training_data */
  g_dispatch[913].fn = HtsOpNotImplemented; /* prepare_sample_identifier */
  g_dispatch[914].fn = HtsOpNotImplemented; /* add_sample_identifier_preparation_data */
  g_dispatch[915].fn = HtsOpNotImplemented; /* create_sample_identifier */
  g_dispatch[916].fn = HtsOpNotImplemented; /* deserialize_shape_model */
  g_dispatch[917].fn = HtsOpNotImplemented; /* read_shape_model */
  g_dispatch[918].fn = HtsOpNotImplemented; /* serialize_shape_model */
  g_dispatch[919].fn = HtsOpNotImplemented; /* write_shape_model */
  g_dispatch[923].fn = HtsOpNotImplemented; /* determine_shape_model_params */
  g_dispatch[924].fn = HtsOpNotImplemented; /* get_shape_model_params */
  g_dispatch[925].fn = HtsOpNotImplemented; /* get_shape_model_origin */
  g_dispatch[926].fn = HtsOpNotImplemented; /* set_shape_model_origin */
  g_dispatch[927].fn = HtsOpNotImplemented; /* find_aniso_shape_models */
  g_dispatch[928].fn = HtsOpNotImplemented; /* find_scaled_shape_models */
  g_dispatch[929].fn = HtsOpNotImplemented; /* find_shape_models */
  g_dispatch[930].fn = HtsOpNotImplemented; /* find_aniso_shape_model */
  g_dispatch[933].fn = HtsOpNotImplemented; /* set_shape_model_metric */
  g_dispatch[934].fn = HtsOpNotImplemented; /* set_shape_model_param */
  g_dispatch[935].fn = HtsOpNotImplemented; /* create_aniso_shape_model_xld */
  g_dispatch[936].fn = HtsOpNotImplemented; /* create_scaled_shape_model_xld */
  g_dispatch[937].fn = HtsOpNotImplemented; /* create_shape_model_xld */
  g_dispatch[938].fn = HtsOpNotImplemented; /* create_aniso_shape_model */
  g_dispatch[941].fn = HtsOpNotImplemented; /* inspect_shape_model */
  g_dispatch[943].fn = HtsOpNotImplemented; /* clear_descriptor_model */
  g_dispatch[944].fn = HtsOpNotImplemented; /* deserialize_descriptor_model */
  g_dispatch[945].fn = HtsOpNotImplemented; /* serialize_descriptor_model */
  g_dispatch[946].fn = HtsOpNotImplemented; /* read_descriptor_model */
  g_dispatch[947].fn = HtsOpNotImplemented; /* write_descriptor_model */
  g_dispatch[948].fn = HtsOpNotImplemented; /* find_calib_descriptor_model */
  g_dispatch[949].fn = HtsOpNotImplemented; /* find_uncalib_descriptor_model */
  g_dispatch[950].fn = HtsOpNotImplemented; /* get_descriptor_model_points */
  g_dispatch[951].fn = HtsOpNotImplemented; /* get_descriptor_model_params */
  g_dispatch[952].fn = HtsOpNotImplemented; /* create_calib_descriptor_model */
  g_dispatch[953].fn = HtsOpNotImplemented; /* create_uncalib_descriptor_model */
  g_dispatch[954].fn = HtsOpNotImplemented; /* get_descriptor_model_results */
  g_dispatch[955].fn = HtsOpNotImplemented; /* get_descriptor_model_origin */
  g_dispatch[956].fn = HtsOpNotImplemented; /* set_descriptor_model_origin */
  g_dispatch[957].fn = HtsOpNotImplemented; /* get_deformable_model_origin */
  g_dispatch[958].fn = HtsOpNotImplemented; /* set_deformable_model_origin */
  g_dispatch[959].fn = HtsOpNotImplemented; /* set_deformable_model_param */
  g_dispatch[960].fn = HtsOpNotImplemented; /* get_deformable_model_params */
  g_dispatch[961].fn = HtsOpNotImplemented; /* get_deformable_model_contours */
  g_dispatch[962].fn = HtsOpNotImplemented; /* determine_deformable_model_params */
  g_dispatch[963].fn = HtsOpNotImplemented; /* deserialize_deformable_model */
  g_dispatch[964].fn = HtsOpNotImplemented; /* serialize_deformable_model */
  g_dispatch[965].fn = HtsOpNotImplemented; /* read_deformable_model */
  g_dispatch[966].fn = HtsOpNotImplemented; /* write_deformable_model */
  g_dispatch[968].fn = HtsOpNotImplemented; /* clear_deformable_model */
  g_dispatch[969].fn = HtsOpNotImplemented; /* find_local_deformable_model */
  g_dispatch[970].fn = HtsOpNotImplemented; /* find_planar_calib_deformable_model */
  g_dispatch[971].fn = HtsOpNotImplemented; /* find_planar_uncalib_deformable_model */
  g_dispatch[972].fn = HtsOpNotImplemented; /* set_local_deformable_model_metric */
  g_dispatch[973].fn = HtsOpNotImplemented; /* set_planar_calib_deformable_model_metric */
  g_dispatch[974].fn = HtsOpNotImplemented; /* set_planar_uncalib_deformable_model_metric */
  g_dispatch[975].fn = HtsOpNotImplemented; /* create_local_deformable_model_xld */
  g_dispatch[976].fn = HtsOpNotImplemented; /* create_planar_calib_deformable_model_xld */
  g_dispatch[977].fn = HtsOpNotImplemented; /* create_planar_uncalib_deformable_model_xld */
  g_dispatch[978].fn = HtsOpNotImplemented; /* create_local_deformable_model */
  g_dispatch[979].fn = HtsOpNotImplemented; /* create_planar_calib_deformable_model */
  g_dispatch[980].fn = HtsOpNotImplemented; /* create_planar_uncalib_deformable_model */
  g_dispatch[982].fn = HtsOpNotImplemented; /* clear_ncc_model */
  g_dispatch[983].fn = HtsOpNotImplemented; /* deserialize_ncc_model */
  g_dispatch[984].fn = HtsOpNotImplemented; /* serialize_ncc_model */
  g_dispatch[985].fn = HtsOpNotImplemented; /* read_ncc_model */
  g_dispatch[986].fn = HtsOpNotImplemented; /* write_ncc_model */
  g_dispatch[987].fn = HtsOpNotImplemented; /* determine_ncc_model_params */
  g_dispatch[988].fn = HtsOpNotImplemented; /* get_ncc_model_params */
  g_dispatch[989].fn = HtsOpNotImplemented; /* get_ncc_model_origin */
  g_dispatch[990].fn = HtsOpNotImplemented; /* set_ncc_model_origin */
  g_dispatch[991].fn = HtsOpNotImplemented; /* find_ncc_model */
  g_dispatch[992].fn = HtsOpNotImplemented; /* set_ncc_model_param */
  g_dispatch[993].fn = HtsOpNotImplemented; /* create_ncc_model */
  g_dispatch[994].fn = HtsOpNotImplemented; /* get_found_component_model */
  g_dispatch[995].fn = HtsOpNotImplemented; /* find_component_model */
  g_dispatch[997].fn = HtsOpNotImplemented; /* clear_component_model */
  g_dispatch[998].fn = HtsOpNotImplemented; /* get_component_model_tree */
  g_dispatch[999].fn = HtsOpNotImplemented; /* get_component_model_params */
  g_dispatch[1000].fn = HtsOpNotImplemented; /* deserialize_component_model */
  g_dispatch[1001].fn = HtsOpNotImplemented; /* serialize_component_model */
  g_dispatch[1002].fn = HtsOpNotImplemented; /* read_component_model */
  g_dispatch[1003].fn = HtsOpNotImplemented; /* write_component_model */
  g_dispatch[1004].fn = HtsOpNotImplemented; /* create_component_model */
  g_dispatch[1005].fn = HtsOpNotImplemented; /* create_trained_component_model */
  g_dispatch[1007].fn = HtsOpNotImplemented; /* clear_training_components */
  g_dispatch[1008].fn = HtsOpNotImplemented; /* get_component_relations */
  g_dispatch[1009].fn = HtsOpNotImplemented; /* get_training_components */
  g_dispatch[1010].fn = HtsOpNotImplemented; /* modify_component_relations */
  g_dispatch[1011].fn = HtsOpNotImplemented; /* deserialize_training_components */
  g_dispatch[1012].fn = HtsOpNotImplemented; /* serialize_training_components */
  g_dispatch[1013].fn = HtsOpNotImplemented; /* read_training_components */
  g_dispatch[1014].fn = HtsOpNotImplemented; /* write_training_components */
  g_dispatch[1015].fn = HtsOpNotImplemented; /* cluster_model_components */
  g_dispatch[1016].fn = HtsOpNotImplemented; /* inspect_clustered_components */
  g_dispatch[1017].fn = HtsOpNotImplemented; /* train_model_components */
  g_dispatch[1018].fn = HtsOpNotImplemented; /* gen_initial_components */
  g_dispatch[1019].fn = HtsOpNotImplemented; /* get_deformable_surface_matching_result */
  g_dispatch[1020].fn = HtsOpNotImplemented; /* clear_deformable_surface_matching_result */
  g_dispatch[1021].fn = HtsOpNotImplemented; /* clear_deformable_surface_model */
  g_dispatch[1022].fn = HtsOpNotImplemented; /* deserialize_deformable_surface_model */
  g_dispatch[1023].fn = HtsOpNotImplemented; /* serialize_deformable_surface_model */
  g_dispatch[1024].fn = HtsOpNotImplemented; /* read_deformable_surface_model */
  g_dispatch[1025].fn = HtsOpNotImplemented; /* write_deformable_surface_model */
  g_dispatch[1026].fn = HtsOpNotImplemented; /* refine_deformable_surface_model */
  g_dispatch[1027].fn = HtsOpNotImplemented; /* find_deformable_surface_model */
  g_dispatch[1028].fn = HtsOpNotImplemented; /* get_deformable_surface_model_param */
  g_dispatch[1029].fn = HtsOpNotImplemented; /* add_deformable_surface_model_reference_point */
  g_dispatch[1030].fn = HtsOpNotImplemented; /* add_deformable_surface_model_sample */
  g_dispatch[1031].fn = HtsOpNotImplemented; /* create_deformable_surface_model */
  g_dispatch[1032].fn = HtsOpNotImplemented; /* get_surface_matching_result */
  g_dispatch[1034].fn = HtsOpNotImplemented; /* clear_surface_matching_result */
  g_dispatch[1036].fn = HtsOpNotImplemented; /* clear_surface_model */
  g_dispatch[1037].fn = HtsOpNotImplemented; /* deserialize_surface_model */
  g_dispatch[1038].fn = HtsOpNotImplemented; /* serialize_surface_model */
  g_dispatch[1039].fn = HtsOpNotImplemented; /* read_surface_model */
  g_dispatch[1040].fn = HtsOpNotImplemented; /* write_surface_model */
  g_dispatch[1041].fn = HtsOpNotImplemented; /* refine_surface_model_pose */
  g_dispatch[1042].fn = HtsOpNotImplemented; /* find_surface_model */
  g_dispatch[1043].fn = HtsOpNotImplemented; /* get_surface_model_param */
  g_dispatch[1044].fn = HtsOpNotImplemented; /* create_surface_model */
  g_dispatch[1045].fn = HtsOpNotImplemented; /* create_cam_pose_look_at_point */
  g_dispatch[1046].fn = HtsOpNotImplemented; /* convert_point_3d_spher_to_cart */
  g_dispatch[1047].fn = HtsOpNotImplemented; /* convert_point_3d_cart_to_spher */
  g_dispatch[1049].fn = HtsOpNotImplemented; /* clear_shape_model_3d */
  g_dispatch[1050].fn = HtsOpNotImplemented; /* deserialize_shape_model_3d */
  g_dispatch[1051].fn = HtsOpNotImplemented; /* serialize_shape_model_3d */
  g_dispatch[1052].fn = HtsOpNotImplemented; /* read_shape_model_3d */
  g_dispatch[1053].fn = HtsOpNotImplemented; /* write_shape_model_3d */
  g_dispatch[1054].fn = HtsOpNotImplemented; /* trans_pose_shape_model_3d */
  g_dispatch[1055].fn = HtsOpNotImplemented; /* project_shape_model_3d */
  g_dispatch[1056].fn = HtsOpNotImplemented; /* get_shape_model_3d_contours */
  g_dispatch[1057].fn = HtsOpNotImplemented; /* get_shape_model_3d_params */
  g_dispatch[1058].fn = HtsOpNotImplemented; /* find_shape_model_3d */
  g_dispatch[1059].fn = HtsOpNotImplemented; /* create_shape_model_3d */
  g_dispatch[1060].fn = HtsOpNotImplemented; /* simplify_object_model_3d */
  g_dispatch[1061].fn = HtsOpNotImplemented; /* distance_object_model_3d */
  g_dispatch[1062].fn = HtsOpNotImplemented; /* union_object_model_3d */
  g_dispatch[1063].fn = HtsOpNotImplemented; /* set_object_model_3d_attrib_mod */
  g_dispatch[1064].fn = HtsOpNotImplemented; /* set_object_model_3d_attrib */
  g_dispatch[1065].fn = HtsOpNotImplemented; /* gen_empty_object_model_3d */
  g_dispatch[1066].fn = HtsOpNotImplemented; /* sample_object_model_3d */
  g_dispatch[1067].fn = HtsOpNotImplemented; /* register_object_model_3d_global */
  g_dispatch[1068].fn = HtsOpNotImplemented; /* register_object_model_3d_pair */
  g_dispatch[1069].fn = HtsOpNotImplemented; /* gen_object_model_3d_from_points */
  g_dispatch[1070].fn = HtsOpNotImplemented; /* gen_box_object_model_3d */
  g_dispatch[1071].fn = HtsOpNotImplemented; /* gen_plane_object_model_3d */
  g_dispatch[1072].fn = HtsOpNotImplemented; /* gen_sphere_object_model_3d_center */
  g_dispatch[1073].fn = HtsOpNotImplemented; /* gen_sphere_object_model_3d */
  g_dispatch[1074].fn = HtsOpNotImplemented; /* gen_cylinder_object_model_3d */
  g_dispatch[1075].fn = HtsOpNotImplemented; /* smallest_bounding_box_object_model_3d */
  g_dispatch[1076].fn = HtsOpNotImplemented; /* smallest_sphere_object_model_3d */
  g_dispatch[1077].fn = HtsOpNotImplemented; /* intersect_plane_object_model_3d */
  g_dispatch[1078].fn = HtsOpNotImplemented; /* convex_hull_object_model_3d */
  g_dispatch[1079].fn = HtsOpNotImplemented; /* select_object_model_3d */
  g_dispatch[1080].fn = HtsOpNotImplemented; /* area_object_model_3d */
  g_dispatch[1081].fn = HtsOpNotImplemented; /* max_diameter_object_model_3d */
  g_dispatch[1082].fn = HtsOpNotImplemented; /* moments_object_model_3d */
  g_dispatch[1083].fn = HtsOpNotImplemented; /* volume_object_model_3d_relative_to_plane */
  g_dispatch[1084].fn = HtsOpNotImplemented; /* reduce_object_model_3d_by_view */
  g_dispatch[1085].fn = HtsOpNotImplemented; /* connection_object_model_3d */
  g_dispatch[1086].fn = HtsOpNotImplemented; /* select_points_object_model_3d */
  g_dispatch[1087].fn = HtsOpNotImplemented; /* get_disp_object_model_3d_info */
  g_dispatch[1088].fn = HtsOpNotImplemented; /* render_object_model_3d */
  g_dispatch[1089].fn = HtsOpNotImplemented; /* disp_object_model_3d */
  g_dispatch[1090].fn = HtsOpNotImplemented; /* copy_object_model_3d */
  g_dispatch[1091].fn = HtsOpNotImplemented; /* prepare_object_model_3d */
  g_dispatch[1092].fn = HtsOpNotImplemented; /* object_model_3d_to_xyz */
  g_dispatch[1093].fn = HtsOpNotImplemented; /* xyz_to_object_model_3d */
  g_dispatch[1094].fn = HtsOpNotImplemented; /* get_object_model_3d_params */
  g_dispatch[1095].fn = HtsOpNotImplemented; /* project_object_model_3d */
  g_dispatch[1096].fn = HtsOpNotImplemented; /* rigid_trans_object_model_3d */
  g_dispatch[1097].fn = HtsOpNotImplemented; /* projective_trans_object_model_3d */
  g_dispatch[1098].fn = HtsOpNotImplemented; /* affine_trans_object_model_3d */
  g_dispatch[1100].fn = HtsOpNotImplemented; /* clear_object_model_3d */
  g_dispatch[1101].fn = HtsOpNotImplemented; /* serialize_object_model_3d */
  g_dispatch[1102].fn = HtsOpNotImplemented; /* deserialize_object_model_3d */
  g_dispatch[1103].fn = HtsOpNotImplemented; /* write_object_model_3d */
  g_dispatch[1104].fn = HtsOpNotImplemented; /* read_object_model_3d */
  g_dispatch[1105].fn = HtsOpNotImplemented; /* read_kalman */
  g_dispatch[1106].fn = HtsOpNotImplemented; /* update_kalman */
  g_dispatch[1107].fn = HtsOpNotImplemented; /* filter_kalman */
  g_dispatch[1108].fn = HtsOpNotImplemented; /* query_operator_info */
  g_dispatch[1109].fn = HtsOpNotImplemented; /* query_param_info */
  g_dispatch[1116].fn = HtsOpNotImplemented; /* search_operator */
  g_dispatch[1119].fn = HtsOpNotImplemented; /* channels_to_image */
  g_dispatch[1120].fn = HtsOpNotImplemented; /* image_to_channels */
  g_dispatch[1121].fn = HtsOpNotImplemented; /* compose7 */
  g_dispatch[1122].fn = HtsOpNotImplemented; /* compose6 */
  g_dispatch[1123].fn = HtsOpNotImplemented; /* compose5 */
  g_dispatch[1124].fn = HtsOpNotImplemented; /* compose4 */
  g_dispatch[1125].fn = HtsOpCompose3;        /* compose3 */
  g_dispatch[1126].fn = HtsOpNotImplemented; /* compose2 */
  g_dispatch[1127].fn = HtsOpNotImplemented; /* decompose7 */
  g_dispatch[1128].fn = HtsOpNotImplemented; /* decompose6 */
  g_dispatch[1129].fn = HtsOpNotImplemented; /* decompose5 */
  g_dispatch[1130].fn = HtsOpNotImplemented; /* decompose4 */
  g_dispatch[1132].fn = HtsOpNotImplemented; /* decompose2 */
  g_dispatch[1134].fn = HtsOpNotImplemented; /* append_channel */
  g_dispatch[1136].fn = HtsOpNotImplemented; /* tile_images_offset */
  g_dispatch[1137].fn = HtsOpTileImages;       /* tile_images */
  g_dispatch[1138].fn = HtsOpNotImplemented; /* tile_channels */
  g_dispatch[1139].fn = HtsOpNotImplemented; /* crop_domain */
  g_dispatch[1142].fn = HtsOpNotImplemented; /* change_format */
  g_dispatch[1144].fn = HtsOpNotImplemented; /* add_channels */
  g_dispatch[1145].fn = HtsOpNotImplemented; /* rectangle1_domain */
  g_dispatch[1149].fn = HtsOpNotImplemented; /* hough_circles */
  g_dispatch[1150].fn = HtsOpNotImplemented; /* hough_circle_trans */
  g_dispatch[1151].fn = HtsOpNotImplemented; /* hough_lines_dir */
  g_dispatch[1152].fn = HtsOpNotImplemented; /* hough_line_trans_dir */
  g_dispatch[1153].fn = HtsOpNotImplemented; /* hough_lines */
  g_dispatch[1154].fn = HtsOpNotImplemented; /* hough_line_trans */
  g_dispatch[1155].fn = HtsOpNotImplemented; /* select_matching_lines */
  g_dispatch[1156].fn = HtsOpNotImplemented; /* find_rectification_grid */
  g_dispatch[1157].fn = HtsOpNotImplemented; /* create_rectification_grid */
  g_dispatch[1158].fn = HtsOpNotImplemented; /* connect_grid_points */
  g_dispatch[1159].fn = HtsOpNotImplemented; /* gen_grid_rectification_map */
  g_dispatch[1160].fn = HtsOpNotImplemented; /* gen_arbitrary_distortion_map */
  g_dispatch[1161].fn = HtsOpNotImplemented; /* get_window_background_image */
  g_dispatch[1162].fn = HtsOpNotImplemented; /* set_drawing_object_callback */
  g_dispatch[1163].fn = HtsOpNotImplemented; /* detach_background_from_window */
  g_dispatch[1164].fn = HtsOpNotImplemented; /* attach_background_to_window */
  g_dispatch[1165].fn = HtsOpNotImplemented; /* detach_drawing_object_from_window */
  g_dispatch[1166].fn = HtsOpNotImplemented; /* attach_drawing_object_to_window */
  g_dispatch[1167].fn = HtsOpNotImplemented; /* update_window_pose */
  g_dispatch[1168].fn = HtsOpNotImplemented; /* unproject_coordinates */
  g_dispatch[1169].fn = HtsOpNotImplemented; /* get_os_window_handle */
  g_dispatch[1170].fn = HtsOpNotImplemented; /* set_window_dc */
  g_dispatch[1171].fn = HtsOpNotImplemented; /* new_extern_window */
  g_dispatch[1172].fn = HtsOpNotImplemented; /* slide_image */
  g_dispatch[1179].fn = HtsOpNotImplemented; /* open_textwindow */
  g_dispatch[1180].fn = HtsOpNotImplemented; /* move_rectangle */
  g_dispatch[1185].fn = HtsOpNotImplemented; /* dump_window */
  g_dispatch[1186].fn = HtsOpNotImplemented; /* copy_rectangle */
  g_dispatch[1189].fn = HtsOpNotImplemented; /* clear_rectangle */
  g_dispatch[1191].fn = HtsOpNotImplemented; /* set_tshape */
  g_dispatch[1193].fn = HtsOpNotImplemented; /* read_string */
  g_dispatch[1194].fn = HtsOpNotImplemented; /* read_char */
  g_dispatch[1195].fn = HtsOpNotImplemented; /* new_line */
  g_dispatch[1196].fn = HtsOpNotImplemented; /* get_tshape */
  g_dispatch[1201].fn = HtsOpNotImplemented; /* query_tshape */
  g_dispatch[1204].fn = HtsOpNotImplemented; /* get_display_scene_3d_info */
  g_dispatch[1205].fn = HtsOpNotImplemented; /* set_scene_3d_to_world_pose */
  g_dispatch[1206].fn = HtsOpNotImplemented; /* set_scene_3d_param */
  g_dispatch[1207].fn = HtsOpNotImplemented; /* set_scene_3d_light_param */
  g_dispatch[1208].fn = HtsOpNotImplemented; /* set_scene_3d_instance_pose */
  g_dispatch[1209].fn = HtsOpNotImplemented; /* set_scene_3d_instance_param */
  g_dispatch[1210].fn = HtsOpNotImplemented; /* set_scene_3d_camera_pose */
  g_dispatch[1211].fn = HtsOpNotImplemented; /* render_scene_3d */
  g_dispatch[1212].fn = HtsOpNotImplemented; /* remove_scene_3d_light */
  g_dispatch[1213].fn = HtsOpNotImplemented; /* remove_scene_3d_instance */
  g_dispatch[1214].fn = HtsOpNotImplemented; /* remove_scene_3d_camera */
  g_dispatch[1215].fn = HtsOpNotImplemented; /* display_scene_3d */
  g_dispatch[1216].fn = HtsOpNotImplemented; /* add_scene_3d_light */
  g_dispatch[1217].fn = HtsOpNotImplemented; /* add_scene_3d_instance */
  g_dispatch[1218].fn = HtsOpNotImplemented; /* add_scene_3d_camera */
  g_dispatch[1219].fn = HtsOpNotImplemented; /* clear_scene_3d */
  g_dispatch[1220].fn = HtsOpNotImplemented; /* create_scene_3d */
  g_dispatch[1225].fn = HtsOpNotImplemented; /* set_pixel */
  g_dispatch[1226].fn = HtsOpNotImplemented; /* set_part_style */
  g_dispatch[1232].fn = HtsOpNotImplemented; /* set_insert */
  g_dispatch[1233].fn = HtsOpNotImplemented; /* set_hsi */
  g_dispatch[1234].fn = HtsOpNotImplemented; /* set_gray */
  g_dispatch[1236].fn = HtsOpNotImplemented; /* set_comprise */
  g_dispatch[1241].fn = HtsOpNotImplemented; /* get_pixel */
  g_dispatch[1242].fn = HtsOpNotImplemented; /* get_part_style */
  g_dispatch[1248].fn = HtsOpNotImplemented; /* get_insert */
  g_dispatch[1249].fn = HtsOpNotImplemented; /* get_hsi */
  g_dispatch[1251].fn = HtsOpNotImplemented; /* get_comprise */
  g_dispatch[1253].fn = HtsOpNotImplemented; /* query_paint */
  g_dispatch[1254].fn = HtsOpNotImplemented; /* query_line_width */
  g_dispatch[1255].fn = HtsOpNotImplemented; /* query_insert */
  g_dispatch[1256].fn = HtsOpNotImplemented; /* query_gray */
  g_dispatch[1257].fn = HtsOpNotImplemented; /* query_colored */
  g_dispatch[1258].fn = HtsOpNotImplemented; /* query_all_colors */
  g_dispatch[1260].fn = HtsOpNotImplemented; /* get_icon */
  g_dispatch[1261].fn = HtsOpNotImplemented; /* set_icon */
  g_dispatch[1263].fn = HtsOpNotImplemented; /* disp_rectangle2 */
  g_dispatch[1265].fn = HtsOpNotImplemented; /* disp_polygon */
  g_dispatch[1269].fn = HtsOpNotImplemented; /* disp_channel */
  g_dispatch[1270].fn = HtsOpNotImplemented; /* disp_color */
  g_dispatch[1271].fn = HtsOpNotImplemented; /* disp_ellipse */
  g_dispatch[1272].fn = HtsOpNotImplemented; /* disp_distribution */
  g_dispatch[1275].fn = HtsOpNotImplemented; /* disp_arc */
  g_dispatch[1277].fn = HtsOpNotImplemented; /* set_mshape */
  g_dispatch[1278].fn = HtsOpNotImplemented; /* get_mshape */
  g_dispatch[1279].fn = HtsOpNotImplemented; /* query_mshape */
  g_dispatch[1280].fn = HtsOpNotImplemented; /* get_mposition_sub_pix */
  g_dispatch[1282].fn = HtsOpNotImplemented; /* get_mbutton_sub_pix */
  g_dispatch[1284].fn = HtsOpNotImplemented; /* write_lut */
  g_dispatch[1285].fn = HtsOpNotImplemented; /* disp_lut */
  g_dispatch[1287].fn = HtsOpNotImplemented; /* get_lut_style */
  g_dispatch[1288].fn = HtsOpNotImplemented; /* set_lut_style */
  g_dispatch[1291].fn = HtsOpNotImplemented; /* get_fix */
  g_dispatch[1292].fn = HtsOpNotImplemented; /* set_fix */
  g_dispatch[1293].fn = HtsOpNotImplemented; /* get_fixed_lut */
  g_dispatch[1294].fn = HtsOpNotImplemented; /* set_fixed_lut */
  g_dispatch[1295].fn = HtsOpNotImplemented; /* create_drawing_object_text */
  g_dispatch[1296].fn = HtsOpNotImplemented; /* get_drawing_object_iconic */
  g_dispatch[1297].fn = HtsOpNotImplemented; /* clear_drawing_object */
  g_dispatch[1298].fn = HtsOpNotImplemented; /* set_drawing_object_params */
  g_dispatch[1299].fn = HtsOpNotImplemented; /* get_drawing_object_params */
  g_dispatch[1300].fn = HtsOpNotImplemented; /* set_drawing_object_xld */
  g_dispatch[1301].fn = HtsOpNotImplemented; /* create_drawing_object_xld */
  g_dispatch[1302].fn = HtsOpNotImplemented; /* create_drawing_object_circle_sector */
  g_dispatch[1303].fn = HtsOpNotImplemented; /* create_drawing_object_ellipse_sector */
  g_dispatch[1304].fn = HtsOpNotImplemented; /* create_drawing_object_line */
  g_dispatch[1305].fn = HtsOpNotImplemented; /* create_drawing_object_circle */
  g_dispatch[1306].fn = HtsOpNotImplemented; /* create_drawing_object_ellipse */
  g_dispatch[1307].fn = HtsOpNotImplemented; /* create_drawing_object_rectangle2 */
  g_dispatch[1308].fn = HtsOpNotImplemented; /* create_drawing_object_rectangle1 */
  g_dispatch[1309].fn = HtsOpNotImplemented; /* drag_region3 */
  g_dispatch[1310].fn = HtsOpNotImplemented; /* drag_region2 */
  g_dispatch[1311].fn = HtsOpNotImplemented; /* drag_region1 */
  g_dispatch[1312].fn = HtsOpNotImplemented; /* draw_nurbs_interp_mod */
  g_dispatch[1313].fn = HtsOpNotImplemented; /* draw_nurbs_interp */
  g_dispatch[1314].fn = HtsOpNotImplemented; /* draw_nurbs_mod */
  g_dispatch[1315].fn = HtsOpNotImplemented; /* draw_nurbs */
  g_dispatch[1316].fn = HtsOpNotImplemented; /* draw_xld_mod */
  g_dispatch[1317].fn = HtsOpNotImplemented; /* draw_xld */
  g_dispatch[1318].fn = HtsOpNotImplemented; /* draw_rectangle2_mod */
  g_dispatch[1319].fn = HtsOpNotImplemented; /* draw_rectangle2 */
  g_dispatch[1320].fn = HtsOpNotImplemented; /* draw_rectangle1_mod */
  g_dispatch[1322].fn = HtsOpNotImplemented; /* draw_point_mod */
  g_dispatch[1324].fn = HtsOpNotImplemented; /* draw_line_mod */
  g_dispatch[1326].fn = HtsOpNotImplemented; /* draw_ellipse_mod */
  g_dispatch[1327].fn = HtsOpNotImplemented; /* draw_ellipse */
  g_dispatch[1328].fn = HtsOpNotImplemented; /* draw_circle_mod */
  g_dispatch[1329].fn = HtsOpNotImplemented; /* draw_circle */
  g_dispatch[1330].fn = HtsOpNotImplemented; /* draw_region */
  g_dispatch[1331].fn = HtsOpNotImplemented; /* draw_polygon */
  g_dispatch[1332].fn = HtsOpNotImplemented; /* projection_pl */
  g_dispatch[1333].fn = HtsOpNotImplemented; /* get_points_ellipse */
  g_dispatch[1334].fn = HtsOpNotImplemented; /* intersection_ll */
  g_dispatch[1335].fn = HtsOpNotImplemented; /* intersection_contours_xld */
  g_dispatch[1336].fn = HtsOpNotImplemented; /* intersection_circle_contour_xld */
  g_dispatch[1337].fn = HtsOpNotImplemented; /* intersection_circles */
  g_dispatch[1338].fn = HtsOpNotImplemented; /* intersection_line_contour_xld */
  g_dispatch[1339].fn = HtsOpNotImplemented; /* intersection_line_circle */
  g_dispatch[1340].fn = HtsOpNotImplemented; /* intersection_lines */
  g_dispatch[1341].fn = HtsOpNotImplemented; /* intersection_segment_contour_xld */
  g_dispatch[1342].fn = HtsOpNotImplemented; /* intersection_segment_circle */
  g_dispatch[1343].fn = HtsOpNotImplemented; /* intersection_segment_line */
  g_dispatch[1344].fn = HtsOpNotImplemented; /* intersection_segments */
  g_dispatch[1345].fn = HtsOpNotImplemented; /* clear_distance_transform_xld */
  g_dispatch[1346].fn = HtsOpNotImplemented; /* apply_distance_transform_xld */
  g_dispatch[1347].fn = HtsOpNotImplemented; /* read_distance_transform_xld */
  g_dispatch[1348].fn = HtsOpNotImplemented; /* deserialize_distance_transform_xld */
  g_dispatch[1349].fn = HtsOpNotImplemented; /* serialize_distance_transform_xld */
  g_dispatch[1350].fn = HtsOpNotImplemented; /* write_distance_transform_xld */
  g_dispatch[1351].fn = HtsOpNotImplemented; /* set_distance_transform_xld_param */
  g_dispatch[1352].fn = HtsOpNotImplemented; /* get_distance_transform_xld_param */
  g_dispatch[1353].fn = HtsOpNotImplemented; /* get_distance_transform_xld_contour */
  g_dispatch[1354].fn = HtsOpNotImplemented; /* create_distance_transform_xld */
  g_dispatch[1355].fn = HtsOpNotImplemented; /* distance_contours_xld */
  g_dispatch[1356].fn = HtsOpNotImplemented; /* distance_cc_min */
  g_dispatch[1357].fn = HtsOpNotImplemented; /* distance_cc */
  g_dispatch[1358].fn = HtsOpNotImplemented; /* distance_sc */
  g_dispatch[1359].fn = HtsOpNotImplemented; /* distance_lc */
  g_dispatch[1360].fn = HtsOpNotImplemented; /* distance_pc */
  g_dispatch[1361].fn = HtsOpNotImplemented; /* distance_sr */
  g_dispatch[1362].fn = HtsOpNotImplemented; /* distance_lr */
  g_dispatch[1363].fn = HtsOpNotImplemented; /* distance_pr */
  g_dispatch[1365].fn = HtsOpNotImplemented; /* angle_ll */
  g_dispatch[1366].fn = HtsOpNotImplemented; /* distance_sl */
  g_dispatch[1367].fn = HtsOpNotImplemented; /* distance_ss */
  g_dispatch[1368].fn = HtsOpNotImplemented; /* distance_ps */
  g_dispatch[1369].fn = HtsOpNotImplemented; /* distance_pl */
  g_dispatch[1371].fn = HtsOpNotImplemented; /* compose_funct_1d */
  g_dispatch[1372].fn = HtsOpNotImplemented; /* invert_funct_1d */
  g_dispatch[1373].fn = HtsOpNotImplemented; /* derivate_funct_1d */
  g_dispatch[1374].fn = HtsOpNotImplemented; /* local_min_max_funct_1d */
  g_dispatch[1375].fn = HtsOpNotImplemented; /* zero_crossings_funct_1d */
  g_dispatch[1376].fn = HtsOpNotImplemented; /* scale_y_funct_1d */
  g_dispatch[1377].fn = HtsOpNotImplemented; /* negate_funct_1d */
  g_dispatch[1378].fn = HtsOpNotImplemented; /* abs_funct_1d */
  g_dispatch[1379].fn = HtsOpNotImplemented; /* get_y_value_funct_1d */
  g_dispatch[1380].fn = HtsOpNotImplemented; /* get_pair_funct_1d */
  g_dispatch[1381].fn = HtsOpNotImplemented; /* num_points_funct_1d */
  g_dispatch[1382].fn = HtsOpNotImplemented; /* y_range_funct_1d */
  g_dispatch[1383].fn = HtsOpNotImplemented; /* x_range_funct_1d */
  g_dispatch[1384].fn = HtsOpNotImplemented; /* funct_1d_to_pairs */
  g_dispatch[1385].fn = HtsOpNotImplemented; /* sample_funct_1d */
  g_dispatch[1386].fn = HtsOpNotImplemented; /* transform_funct_1d */
  g_dispatch[1387].fn = HtsOpNotImplemented; /* match_funct_1d_trans */
  g_dispatch[1388].fn = HtsOpNotImplemented; /* distance_funct_1d */
  g_dispatch[1389].fn = HtsOpNotImplemented; /* smooth_funct_1d_gauss */
  g_dispatch[1390].fn = HtsOpNotImplemented; /* integrate_funct_1d */
  g_dispatch[1391].fn = HtsOpNotImplemented; /* read_funct_1d */
  g_dispatch[1392].fn = HtsOpNotImplemented; /* write_funct_1d */
  g_dispatch[1393].fn = HtsOpNotImplemented; /* create_funct_1d_array */
  g_dispatch[1394].fn = HtsOpNotImplemented; /* create_funct_1d_pairs */
  g_dispatch[1395].fn = HtsOpNotImplemented; /* smooth_funct_1d_mean */
  g_dispatch[1396].fn = HtsOpNotImplemented; /* texture_laws */
  g_dispatch[1397].fn = HtsOpNotImplemented; /* deviation_image */
  g_dispatch[1398].fn = HtsOpNotImplemented; /* entropy_image */
  g_dispatch[1399].fn = HtsOpNotImplemented; /* isotropic_diffusion */
  g_dispatch[1400].fn = HtsOpNotImplemented; /* anisotropic_diffusion */
  g_dispatch[1401].fn = HtsOpNotImplemented; /* smooth_image */
  g_dispatch[1402].fn = HtsOpNotImplemented; /* sigma_image */
  g_dispatch[1403].fn = HtsOpNotImplemented; /* midrange_image */
  g_dispatch[1404].fn = HtsOpNotImplemented; /* trimmed_mean */
  g_dispatch[1405].fn = HtsOpNotImplemented; /* median_separate */
  g_dispatch[1406].fn = HtsOpNotImplemented; /* median_rect */
  g_dispatch[1408].fn = HtsOpNotImplemented; /* median_weighted */
  g_dispatch[1409].fn = HtsOpNotImplemented; /* rank_rect */
  g_dispatch[1410].fn = HtsOpNotImplemented; /* rank_image */
  g_dispatch[1411].fn = HtsOpNotImplemented; /* dual_rank */
  g_dispatch[1413].fn = HtsOpNotImplemented; /* info_smooth */
  g_dispatch[1414].fn = HtsOpNotImplemented; /* binomial_filter */
  g_dispatch[1415].fn = HtsOpNotImplemented; /* gauss_image */
  g_dispatch[1416].fn = HtsOpNotImplemented; /* gauss_filter */
  g_dispatch[1417].fn = HtsOpNotImplemented; /* eliminate_min_max */
  g_dispatch[1418].fn = HtsOpNotImplemented; /* fill_interlace */
  g_dispatch[1419].fn = HtsOpNotImplemented; /* rank_n */
  g_dispatch[1420].fn = HtsOpNotImplemented; /* mean_n */
  g_dispatch[1421].fn = HtsOpNotImplemented; /* eliminate_sp */
  g_dispatch[1422].fn = HtsOpNotImplemented; /* mean_sp */
  g_dispatch[1423].fn = HtsOpNotImplemented; /* points_sojka */
  g_dispatch[1424].fn = HtsOpNotImplemented; /* dots_image */
  g_dispatch[1425].fn = HtsOpNotImplemented; /* local_min_sub_pix */
  g_dispatch[1426].fn = HtsOpNotImplemented; /* local_max_sub_pix */
  g_dispatch[1427].fn = HtsOpNotImplemented; /* saddle_points_sub_pix */
  g_dispatch[1428].fn = HtsOpNotImplemented; /* critical_points_sub_pix */
  g_dispatch[1429].fn = HtsOpNotImplemented; /* points_harris */
  g_dispatch[1430].fn = HtsOpNotImplemented; /* points_harris_binomial */
  g_dispatch[1431].fn = HtsOpNotImplemented; /* points_lepetit */
  g_dispatch[1432].fn = HtsOpNotImplemented; /* points_foerstner */
  g_dispatch[1433].fn = HtsOpNotImplemented; /* estimate_noise */
  g_dispatch[1434].fn = HtsOpNotImplemented; /* noise_distribution_mean */
  g_dispatch[1435].fn = HtsOpNotImplemented; /* add_noise_white */
  g_dispatch[1436].fn = HtsOpNotImplemented; /* add_noise_distribution */
  g_dispatch[1437].fn = HtsOpNotImplemented; /* gauss_distribution */
  g_dispatch[1438].fn = HtsOpNotImplemented; /* sp_distribution */
  g_dispatch[1439].fn = HtsOpNotImplemented; /* deviation_n */
  g_dispatch[1440].fn = HtsOpNotImplemented; /* inpainting_texture */
  g_dispatch[1441].fn = HtsOpNotImplemented; /* inpainting_ct */
  g_dispatch[1442].fn = HtsOpNotImplemented; /* inpainting_mcf */
  g_dispatch[1443].fn = HtsOpNotImplemented; /* inpainting_ced */
  g_dispatch[1444].fn = HtsOpNotImplemented; /* inpainting_aniso */
  g_dispatch[1445].fn = HtsOpNotImplemented; /* harmonic_interpolation */
  g_dispatch[1446].fn = HtsOpNotImplemented; /* expand_domain_gray */
  g_dispatch[1447].fn = HtsOpNotImplemented; /* topographic_sketch */
  g_dispatch[1448].fn = HtsOpNotImplemented; /* linear_trans_color */
  g_dispatch[1449].fn = HtsOpNotImplemented; /* gen_principal_comp_trans */
  g_dispatch[1450].fn = HtsOpNotImplemented; /* principal_comp */
  g_dispatch[1451].fn = HtsOpNotImplemented; /* fuzzy_entropy */
  g_dispatch[1452].fn = HtsOpNotImplemented; /* fuzzy_perimeter */
  g_dispatch[1455].fn = HtsOpNotImplemented; /* gray_erosion_shape */
  g_dispatch[1456].fn = HtsOpNotImplemented; /* gray_dilation_shape */
  g_dispatch[1457].fn = HtsOpNotImplemented; /* gray_range_rect */
  g_dispatch[1460].fn = HtsOpNotImplemented; /* gray_erosion_rect */
  g_dispatch[1461].fn = HtsOpNotImplemented; /* gray_dilation_rect */
  g_dispatch[1462].fn = HtsOpNotImplemented; /* gray_skeleton */
  g_dispatch[1463].fn = HtsOpNotImplemented; /* lut_trans */
  g_dispatch[1464].fn = HtsOpNotImplemented; /* convol_image */
  g_dispatch[1466].fn = HtsOpNotImplemented; /* real_to_vector_field */
  g_dispatch[1467].fn = HtsOpNotImplemented; /* vector_field_to_real */
  g_dispatch[1468].fn = HtsOpNotImplemented; /* real_to_complex */
  g_dispatch[1469].fn = HtsOpNotImplemented; /* complex_to_real */
  g_dispatch[1470].fn = HtsOpNotImplemented; /* region_to_mean */
  g_dispatch[1471].fn = HtsOpNotImplemented; /* gray_inside */
  g_dispatch[1472].fn = HtsOpNotImplemented; /* symmetry */
  g_dispatch[1473].fn = HtsOpNotImplemented; /* select_grayvalues_from_channels */
  g_dispatch[1474].fn = HtsOpNotImplemented; /* depth_from_focus */
  g_dispatch[1475].fn = HtsOpNotImplemented; /* scene_flow_calib */
  g_dispatch[1476].fn = HtsOpNotImplemented; /* scene_flow_uncalib */
  g_dispatch[1477].fn = HtsOpNotImplemented; /* unwarp_image_vector_field */
  g_dispatch[1478].fn = HtsOpNotImplemented; /* derivate_vector_field */
  g_dispatch[1479].fn = HtsOpNotImplemented; /* vector_field_length */
  g_dispatch[1480].fn = HtsOpNotImplemented; /* optical_flow_mg */
  g_dispatch[1481].fn = HtsOpNotImplemented; /* exhaustive_match_mg */
  g_dispatch[1482].fn = HtsOpNotImplemented; /* create_template_rot */
  g_dispatch[1483].fn = HtsOpNotImplemented; /* create_template */
  g_dispatch[1484].fn = HtsOpNotImplemented; /* serialize_template */
  g_dispatch[1485].fn = HtsOpNotImplemented; /* deserialize_template */
  g_dispatch[1486].fn = HtsOpNotImplemented; /* write_template */
  g_dispatch[1487].fn = HtsOpNotImplemented; /* read_template */
  g_dispatch[1489].fn = HtsOpNotImplemented; /* clear_template */
  g_dispatch[1490].fn = HtsOpNotImplemented; /* set_offset_template */
  g_dispatch[1491].fn = HtsOpNotImplemented; /* set_reference_template */
  g_dispatch[1492].fn = HtsOpNotImplemented; /* adapt_template */
  g_dispatch[1493].fn = HtsOpNotImplemented; /* fast_match_mg */
  g_dispatch[1494].fn = HtsOpNotImplemented; /* best_match_pre_mg */
  g_dispatch[1495].fn = HtsOpNotImplemented; /* best_match_mg */
  g_dispatch[1496].fn = HtsOpNotImplemented; /* fast_match */
  g_dispatch[1497].fn = HtsOpNotImplemented; /* best_match_rot_mg */
  g_dispatch[1498].fn = HtsOpNotImplemented; /* best_match_rot */
  g_dispatch[1499].fn = HtsOpNotImplemented; /* best_match */
  g_dispatch[1500].fn = HtsOpNotImplemented; /* exhaustive_match */
  g_dispatch[1501].fn = HtsOpNotImplemented; /* corner_response */
  g_dispatch[1502].fn = HtsOpNotImplemented; /* gen_gauss_pyramid */
  g_dispatch[1503].fn = HtsOpNotImplemented; /* monotony */
  g_dispatch[1504].fn = HtsOpNotImplemented; /* bandpass_image */
  g_dispatch[1505].fn = HtsOpNotImplemented; /* lines_color */
  g_dispatch[1506].fn = HtsOpNotImplemented; /* lines_gauss */
  g_dispatch[1507].fn = HtsOpNotImplemented; /* lines_facet */
  g_dispatch[1508].fn = HtsOpNotImplemented; /* gen_filter_mask */
  g_dispatch[1509].fn = HtsOpNotImplemented; /* gen_mean_filter */
  g_dispatch[1510].fn = HtsOpNotImplemented; /* gen_gauss_filter */
  g_dispatch[1511].fn = HtsOpNotImplemented; /* gen_derivative_filter */
  g_dispatch[1512].fn = HtsOpNotImplemented; /* gen_std_bandpass */
  g_dispatch[1513].fn = HtsOpNotImplemented; /* gen_sin_bandpass */
  g_dispatch[1514].fn = HtsOpNotImplemented; /* gen_bandfilter */
  g_dispatch[1515].fn = HtsOpNotImplemented; /* gen_bandpass */
  g_dispatch[1516].fn = HtsOpNotImplemented; /* gen_lowpass */
  g_dispatch[1517].fn = HtsOpNotImplemented; /* gen_highpass */
  g_dispatch[1518].fn = HtsOpNotImplemented; /* power_ln */
  g_dispatch[1519].fn = HtsOpNotImplemented; /* power_real */
  g_dispatch[1520].fn = HtsOpNotImplemented; /* power_byte */
  g_dispatch[1521].fn = HtsOpNotImplemented; /* phase_deg */
  g_dispatch[1522].fn = HtsOpNotImplemented; /* phase_rad */
  g_dispatch[1523].fn = HtsOpNotImplemented; /* energy_gabor */
  g_dispatch[1524].fn = HtsOpNotImplemented; /* convol_gabor */
  g_dispatch[1525].fn = HtsOpNotImplemented; /* gen_gabor */
  g_dispatch[1526].fn = HtsOpNotImplemented; /* phase_correlation_fft */
  g_dispatch[1527].fn = HtsOpNotImplemented; /* correlation_fft */
  g_dispatch[1528].fn = HtsOpNotImplemented; /* convol_fft */
  g_dispatch[1529].fn = HtsOpNotImplemented; /* deserialize_fft_optimization_data */
  g_dispatch[1530].fn = HtsOpNotImplemented; /* serialize_fft_optimization_data */
  g_dispatch[1531].fn = HtsOpNotImplemented; /* read_fft_optimization_data */
  g_dispatch[1532].fn = HtsOpNotImplemented; /* write_fft_optimization_data */
  g_dispatch[1533].fn = HtsOpNotImplemented; /* optimize_rft_speed */
  g_dispatch[1534].fn = HtsOpNotImplemented; /* optimize_fft_speed */
  g_dispatch[1535].fn = HtsOpNotImplemented; /* rft_generic */
  g_dispatch[1536].fn = HtsOpNotImplemented; /* fft_image_inv */
  g_dispatch[1537].fn = HtsOpNotImplemented; /* fft_image */
  g_dispatch[1538].fn = HtsOpNotImplemented; /* fft_generic */
  g_dispatch[1539].fn = HtsOpNotImplemented; /* shock_filter */
  g_dispatch[1540].fn = HtsOpNotImplemented; /* mean_curvature_flow */
  g_dispatch[1541].fn = HtsOpNotImplemented; /* coherence_enhancing_diff */
  g_dispatch[1542].fn = HtsOpNotImplemented; /* equ_histo_image */
  g_dispatch[1543].fn = HtsOpNotImplemented; /* illuminate */
  g_dispatch[1545].fn = HtsOpNotImplemented; /* scale_image_max */
  g_dispatch[1546].fn = HtsOpNotImplemented; /* robinson_dir */
  g_dispatch[1547].fn = HtsOpNotImplemented; /* robinson_amp */
  g_dispatch[1548].fn = HtsOpNotImplemented; /* kirsch_dir */
  g_dispatch[1549].fn = HtsOpNotImplemented; /* kirsch_amp */
  g_dispatch[1550].fn = HtsOpNotImplemented; /* frei_dir */
  g_dispatch[1551].fn = HtsOpNotImplemented; /* frei_amp */
  g_dispatch[1552].fn = HtsOpNotImplemented; /* prewitt_dir */
  g_dispatch[1553].fn = HtsOpNotImplemented; /* prewitt_amp */
  g_dispatch[1555].fn = HtsOpNotImplemented; /* sobel_dir */
  g_dispatch[1556].fn = HtsOpNotImplemented; /* roberts */
  g_dispatch[1557].fn = HtsOpNotImplemented; /* laplace */
  g_dispatch[1558].fn = HtsOpNotImplemented; /* highpass_image */
  g_dispatch[1559].fn = HtsOpNotImplemented; /* info_edges */
  g_dispatch[1560].fn = HtsOpNotImplemented; /* edges_color_sub_pix */
  g_dispatch[1561].fn = HtsOpNotImplemented; /* edges_color */
  g_dispatch[1562].fn = HtsOpNotImplemented; /* edges_sub_pix */
  g_dispatch[1563].fn = HtsOpNotImplemented; /* edges_image */
  g_dispatch[1564].fn = HtsOpNotImplemented; /* derivate_gauss */
  g_dispatch[1565].fn = HtsOpNotImplemented; /* laplace_of_gauss */
  g_dispatch[1566].fn = HtsOpNotImplemented; /* diff_of_gauss */
  g_dispatch[1567].fn = HtsOpNotImplemented; /* close_edges_length */
  g_dispatch[1568].fn = HtsOpNotImplemented; /* close_edges */
  g_dispatch[1569].fn = HtsOpNotImplemented; /* detect_edge_segments */
  g_dispatch[1571].fn = HtsOpNotImplemented; /* clear_color_trans_lut */
  g_dispatch[1572].fn = HtsOpNotImplemented; /* apply_color_trans_lut */
  g_dispatch[1573].fn = HtsOpNotImplemented; /* create_color_trans_lut */
  g_dispatch[1574].fn = HtsOpNotImplemented; /* cfa_to_rgb */
  g_dispatch[1576].fn = HtsOpNotImplemented; /* rgb3_to_gray */
  g_dispatch[1577].fn = HtsOpNotImplemented; /* trans_from_rgb */
  g_dispatch[1578].fn = HtsOpNotImplemented; /* trans_to_rgb */
  g_dispatch[1579].fn = HtsOpNotImplemented; /* bit_mask */
  g_dispatch[1580].fn = HtsOpNotImplemented; /* bit_slice */
  g_dispatch[1581].fn = HtsOpNotImplemented; /* bit_rshift */
  g_dispatch[1582].fn = HtsOpNotImplemented; /* bit_lshift */
  g_dispatch[1583].fn = HtsOpNotImplemented; /* bit_not */
  g_dispatch[1584].fn = HtsOpNotImplemented; /* bit_xor */
  g_dispatch[1585].fn = HtsOpNotImplemented; /* bit_or */
  g_dispatch[1586].fn = HtsOpNotImplemented; /* bit_and */
  g_dispatch[1587].fn = HtsOpNotImplemented; /* gamma_image */
  g_dispatch[1588].fn = HtsOpNotImplemented; /* pow_image */
  g_dispatch[1589].fn = HtsOpNotImplemented; /* exp_image */
  g_dispatch[1590].fn = HtsOpNotImplemented; /* log_image */
  g_dispatch[1591].fn = HtsOpNotImplemented; /* atan2_image */
  g_dispatch[1592].fn = HtsOpNotImplemented; /* atan_image */
  g_dispatch[1593].fn = HtsOpNotImplemented; /* acos_image */
  g_dispatch[1594].fn = HtsOpNotImplemented; /* asin_image */
  g_dispatch[1595].fn = HtsOpNotImplemented; /* tan_image */
  g_dispatch[1596].fn = HtsOpNotImplemented; /* cos_image */
  g_dispatch[1597].fn = HtsOpNotImplemented; /* sin_image */
  g_dispatch[1598].fn = HtsOpNotImplemented; /* abs_diff_image */
  g_dispatch[1599].fn = HtsOpSqrtImage;
  g_dispatch[1606].fn = HtsOpNotImplemented; /* min_image */
  g_dispatch[1607].fn = HtsOpNotImplemented; /* max_image */
  g_dispatch[1609].fn = HtsOpNotImplemented; /* adjust_mosaic_images */
  g_dispatch[1610].fn = HtsOpNotImplemented; /* gen_cube_map_mosaic */
  g_dispatch[1611].fn = HtsOpNotImplemented; /* gen_spherical_mosaic */
  g_dispatch[1612].fn = HtsOpNotImplemented; /* gen_bundle_adjusted_mosaic */
  g_dispatch[1613].fn = HtsOpNotImplemented; /* gen_projective_mosaic */
  g_dispatch[1620].fn = HtsOpMirrorImage;
  g_dispatch[1622].fn = HtsOpNotImplemented; /* polar_trans_image_inv */
  g_dispatch[1623].fn = HtsOpNotImplemented; /* polar_trans_image_ext */
  g_dispatch[1624].fn = HtsOpNotImplemented; /* polar_trans_image */
  g_dispatch[1625].fn = HtsOpNotImplemented; /* vector_field_to_hom_mat2d */
  g_dispatch[1626].fn = HtsOpNotImplemented; /* deserialize_xld */
  g_dispatch[1627].fn = HtsOpNotImplemented; /* serialize_xld */
  g_dispatch[1628].fn = HtsOpNotImplemented; /* read_polygon_xld_dxf */
  g_dispatch[1629].fn = HtsOpNotImplemented; /* write_polygon_xld_dxf */
  g_dispatch[1630].fn = HtsOpNotImplemented; /* read_contour_xld_dxf */
  g_dispatch[1631].fn = HtsOpNotImplemented; /* write_contour_xld_dxf */
  g_dispatch[1633].fn = HtsOpNotImplemented; /* set_current_dir */
  g_dispatch[1634].fn = HtsOpNotImplemented; /* get_current_dir */
  g_dispatch[1640].fn = HtsOpNotImplemented; /* read_object */
  g_dispatch[1641].fn = HtsOpNotImplemented; /* write_object */
  g_dispatch[1642].fn = HtsOpNotImplemented; /* deserialize_object */
  g_dispatch[1643].fn = HtsOpNotImplemented; /* serialize_object */
  g_dispatch[1644].fn = HtsOpNotImplemented; /* deserialize_image */
  g_dispatch[1645].fn = HtsOpNotImplemented; /* serialize_image */
  g_dispatch[1646].fn = HtsOpNotImplemented; /* deserialize_region */
  g_dispatch[1647].fn = HtsOpNotImplemented; /* serialize_region */
  g_dispatch[1648].fn = HtsOpNotImplemented; /* write_region */
  g_dispatch[1650].fn = HtsOpNotImplemented; /* read_sequence */
  g_dispatch[1651].fn = HtsOpNotImplemented; /* read_region */
  g_dispatch[1661].fn = HtsOpNotImplemented; /* test_closed_xld */
  g_dispatch[1662].fn = HtsOpNotImplemented; /* get_grayval_contour_xld */
  g_dispatch[1663].fn = HtsOpNotImplemented; /* moments_any_points_xld */
  g_dispatch[1669].fn = HtsOpNotImplemented; /* test_self_intersection_xld */
  g_dispatch[1670].fn = HtsOpNotImplemented; /* select_xld_point */
  g_dispatch[1671].fn = HtsOpNotImplemented; /* test_xld_point */
  g_dispatch[1672].fn = HtsOpNotImplemented; /* select_shape_xld */
  g_dispatch[1683].fn = HtsOpNotImplemented; /* shape_trans_xld */
  g_dispatch[1685].fn = HtsOpNotImplemented; /* moments_any_xld */
  g_dispatch[1698].fn = HtsOpNotImplemented; /* runlength_features */
  g_dispatch[1699].fn = HtsOpNotImplemented; /* find_neighbors */
  g_dispatch[1703].fn = HtsOpNotImplemented; /* distance_rr_min */
  g_dispatch[1704].fn = HtsOpNotImplemented; /* distance_rr_min_dil */
  g_dispatch[1707].fn = HtsOpNotImplemented; /* get_region_index */
  g_dispatch[1708].fn = HtsOpNotImplemented; /* select_region_point */
  g_dispatch[1716].fn = HtsOpNotImplemented; /* select_region_spatial */
  g_dispatch[1717].fn = HtsOpNotImplemented; /* spatial_relation */
  g_dispatch[1726].fn = HtsOpNotImplemented; /* runlength_distribution */
  g_dispatch[1730].fn = HtsOpNotImplemented; /* select_lines_longest */
  g_dispatch[1731].fn = HtsOpNotImplemented; /* partition_lines */
  g_dispatch[1732].fn = HtsOpNotImplemented; /* select_lines */
  g_dispatch[1733].fn = HtsOpNotImplemented; /* line_position */
  g_dispatch[1734].fn = HtsOpNotImplemented; /* line_orientation */
  g_dispatch[1735].fn = HtsOpNotImplemented; /* approx_chain_simple */
  g_dispatch[1736].fn = HtsOpNotImplemented; /* approx_chain */
  g_dispatch[1737].fn = HtsOpNotImplemented; /* fit_surface_first_order */
  g_dispatch[1738].fn = HtsOpNotImplemented; /* fit_surface_second_order */
  g_dispatch[1739].fn = HtsOpNotImplemented; /* gen_image_surface_second_order */
  g_dispatch[1740].fn = HtsOpNotImplemented; /* gen_image_surface_first_order */
  g_dispatch[1741].fn = HtsOpNotImplemented; /* shape_histo_point */
  g_dispatch[1742].fn = HtsOpNotImplemented; /* shape_histo_all */
  g_dispatch[1748].fn = HtsOpNotImplemented; /* histo_2dim */
  g_dispatch[1751].fn = HtsOpNotImplemented; /* entropy_gray */
  g_dispatch[1752].fn = HtsOpNotImplemented; /* cooc_feature_matrix */
  g_dispatch[1753].fn = HtsOpNotImplemented; /* cooc_feature_image */
  g_dispatch[1754].fn = HtsOpNotImplemented; /* gen_cooc_matrix */
  g_dispatch[1756].fn = HtsOpNotImplemented; /* plane_deviation */
  g_dispatch[1760].fn = HtsOpNotImplemented; /* get_data_code_2d_objects */
  g_dispatch[1761].fn = HtsOpNotImplemented; /* get_data_code_2d_results */
  g_dispatch[1763].fn = HtsOpNotImplemented; /* set_data_code_2d_param */
  g_dispatch[1764].fn = HtsOpNotImplemented; /* get_data_code_2d_param */
  g_dispatch[1765].fn = HtsOpNotImplemented; /* query_data_code_2d_params */
  g_dispatch[1766].fn = HtsOpNotImplemented; /* deserialize_data_code_2d_model */
  g_dispatch[1767].fn = HtsOpNotImplemented; /* serialize_data_code_2d_model */
  g_dispatch[1768].fn = HtsOpNotImplemented; /* read_data_code_2d_model */
  g_dispatch[1769].fn = HtsOpNotImplemented; /* write_data_code_2d_model */
  g_dispatch[1771].fn = HtsOpClearDataCode2DModel; g_dispatch[1771].status = 1;
  g_dispatch[1773].fn = HtsOpNotImplemented; /* deserialize_class_train_data */
  g_dispatch[1774].fn = HtsOpNotImplemented; /* serialize_class_train_data */
  g_dispatch[1775].fn = HtsOpNotImplemented; /* read_class_train_data */
  g_dispatch[1776].fn = HtsOpNotImplemented; /* write_class_train_data */
  g_dispatch[1777].fn = HtsOpNotImplemented; /* select_sub_feature_class_train_data */
  g_dispatch[1778].fn = HtsOpNotImplemented; /* set_feature_lengths_class_train_data */
  g_dispatch[1779].fn = HtsOpNotImplemented; /* get_class_train_data_gmm */
  g_dispatch[1780].fn = HtsOpNotImplemented; /* add_class_train_data_gmm */
  g_dispatch[1781].fn = HtsOpNotImplemented; /* get_class_train_data_mlp */
  g_dispatch[1782].fn = HtsOpNotImplemented; /* add_class_train_data_mlp */
  g_dispatch[1783].fn = HtsOpNotImplemented; /* get_class_train_data_knn */
  g_dispatch[1784].fn = HtsOpNotImplemented; /* add_class_train_data_knn */
  g_dispatch[1785].fn = HtsOpNotImplemented; /* get_class_train_data_svm */
  g_dispatch[1786].fn = HtsOpNotImplemented; /* add_class_train_data_svm */
  g_dispatch[1787].fn = HtsOpNotImplemented; /* get_sample_num_class_train_data */
  g_dispatch[1788].fn = HtsOpNotImplemented; /* get_sample_class_train_data */
  g_dispatch[1790].fn = HtsOpNotImplemented; /* clear_class_train_data */
  g_dispatch[1791].fn = HtsOpNotImplemented; /* add_sample_class_train_data */
  g_dispatch[1792].fn = HtsOpNotImplemented; /* create_class_train_data */
  g_dispatch[1793].fn = HtsOpNotImplemented; /* select_feature_set_mlp */
  g_dispatch[1794].fn = HtsOpNotImplemented; /* select_feature_set_svm */
  g_dispatch[1795].fn = HtsOpNotImplemented; /* select_feature_set_gmm */
  g_dispatch[1796].fn = HtsOpNotImplemented; /* select_feature_set_knn */
  g_dispatch[1798].fn = HtsOpNotImplemented; /* clear_class_knn */
  g_dispatch[1799].fn = HtsOpNotImplemented; /* get_sample_num_class_knn */
  g_dispatch[1800].fn = HtsOpNotImplemented; /* get_sample_class_knn */
  g_dispatch[1801].fn = HtsOpNotImplemented; /* deserialize_class_knn */
  g_dispatch[1802].fn = HtsOpNotImplemented; /* serialize_class_knn */
  g_dispatch[1803].fn = HtsOpNotImplemented; /* read_class_knn */
  g_dispatch[1804].fn = HtsOpNotImplemented; /* write_class_knn */
  g_dispatch[1805].fn = HtsOpNotImplemented; /* get_params_class_knn */
  g_dispatch[1806].fn = HtsOpNotImplemented; /* set_params_class_knn */
  g_dispatch[1807].fn = HtsOpNotImplemented; /* classify_class_knn */
  g_dispatch[1808].fn = HtsOpNotImplemented; /* train_class_knn */
  g_dispatch[1809].fn = HtsOpNotImplemented; /* add_sample_class_knn */
  g_dispatch[1810].fn = HtsOpNotImplemented; /* create_class_knn */
  g_dispatch[1812].fn = HtsOpNotImplemented; /* clear_class_lut */
  g_dispatch[1813].fn = HtsOpNotImplemented; /* create_class_lut_knn */
  g_dispatch[1814].fn = HtsOpNotImplemented; /* create_class_lut_gmm */
  g_dispatch[1815].fn = HtsOpNotImplemented; /* create_class_lut_svm */
  g_dispatch[1816].fn = HtsOpNotImplemented; /* create_class_lut_mlp */
  g_dispatch[1818].fn = HtsOpNotImplemented; /* clear_class_gmm */
  g_dispatch[1819].fn = HtsOpNotImplemented; /* clear_samples_class_gmm */
  g_dispatch[1820].fn = HtsOpNotImplemented; /* deserialize_class_gmm */
  g_dispatch[1821].fn = HtsOpNotImplemented; /* serialize_class_gmm */
  g_dispatch[1822].fn = HtsOpNotImplemented; /* read_class_gmm */
  g_dispatch[1823].fn = HtsOpNotImplemented; /* write_class_gmm */
  g_dispatch[1824].fn = HtsOpNotImplemented; /* read_samples_class_gmm */
  g_dispatch[1825].fn = HtsOpNotImplemented; /* write_samples_class_gmm */
  g_dispatch[1826].fn = HtsOpNotImplemented; /* classify_class_gmm */
  g_dispatch[1827].fn = HtsOpNotImplemented; /* evaluate_class_gmm */
  g_dispatch[1828].fn = HtsOpNotImplemented; /* train_class_gmm */
  g_dispatch[1829].fn = HtsOpNotImplemented; /* get_prep_info_class_gmm */
  g_dispatch[1830].fn = HtsOpNotImplemented; /* get_sample_num_class_gmm */
  g_dispatch[1831].fn = HtsOpNotImplemented; /* get_sample_class_gmm */
  g_dispatch[1832].fn = HtsOpNotImplemented; /* add_sample_class_gmm */
  g_dispatch[1833].fn = HtsOpNotImplemented; /* get_params_class_gmm */
  g_dispatch[1834].fn = HtsOpNotImplemented; /* create_class_gmm */
  g_dispatch[1836].fn = HtsOpNotImplemented; /* clear_class_svm */
  g_dispatch[1837].fn = HtsOpNotImplemented; /* clear_samples_class_svm */
  g_dispatch[1838].fn = HtsOpNotImplemented; /* deserialize_class_svm */
  g_dispatch[1839].fn = HtsOpNotImplemented; /* serialize_class_svm */
  g_dispatch[1840].fn = HtsOpNotImplemented; /* read_class_svm */
  g_dispatch[1841].fn = HtsOpNotImplemented; /* write_class_svm */
  g_dispatch[1842].fn = HtsOpNotImplemented; /* read_samples_class_svm */
  g_dispatch[1843].fn = HtsOpNotImplemented; /* write_samples_class_svm */
  g_dispatch[1844].fn = HtsOpNotImplemented; /* evaluate_class_svm */
  g_dispatch[1845].fn = HtsOpNotImplemented; /* classify_class_svm */
  g_dispatch[1846].fn = HtsOpNotImplemented; /* reduce_class_svm */
  g_dispatch[1847].fn = HtsOpNotImplemented; /* train_class_svm */
  g_dispatch[1848].fn = HtsOpNotImplemented; /* get_prep_info_class_svm */
  g_dispatch[1849].fn = HtsOpNotImplemented; /* get_support_vector_num_class_svm */
  g_dispatch[1850].fn = HtsOpNotImplemented; /* get_support_vector_class_svm */
  g_dispatch[1851].fn = HtsOpNotImplemented; /* get_sample_num_class_svm */
  g_dispatch[1852].fn = HtsOpNotImplemented; /* get_sample_class_svm */
  g_dispatch[1853].fn = HtsOpNotImplemented; /* add_sample_class_svm */
  g_dispatch[1854].fn = HtsOpNotImplemented; /* get_params_class_svm */
  g_dispatch[1855].fn = HtsOpNotImplemented; /* create_class_svm */
  g_dispatch[1857].fn = HtsOpNotImplemented; /* clear_class_mlp */
  g_dispatch[1858].fn = HtsOpNotImplemented; /* clear_samples_class_mlp */
  g_dispatch[1859].fn = HtsOpNotImplemented; /* deserialize_class_mlp */
  g_dispatch[1860].fn = HtsOpNotImplemented; /* serialize_class_mlp */
  g_dispatch[1861].fn = HtsOpNotImplemented; /* read_class_mlp */
  g_dispatch[1862].fn = HtsOpNotImplemented; /* write_class_mlp */
  g_dispatch[1863].fn = HtsOpNotImplemented; /* read_samples_class_mlp */
  g_dispatch[1864].fn = HtsOpNotImplemented; /* write_samples_class_mlp */
  g_dispatch[1865].fn = HtsOpNotImplemented; /* classify_class_mlp */
  g_dispatch[1866].fn = HtsOpNotImplemented; /* evaluate_class_mlp */
  g_dispatch[1867].fn = HtsOpNotImplemented; /* train_class_mlp */
  g_dispatch[1868].fn = HtsOpNotImplemented; /* get_prep_info_class_mlp */
  g_dispatch[1869].fn = HtsOpNotImplemented; /* get_sample_num_class_mlp */
  g_dispatch[1870].fn = HtsOpNotImplemented; /* get_sample_class_mlp */
  g_dispatch[1871].fn = HtsOpNotImplemented; /* get_rejection_params_class_mlp */
  g_dispatch[1872].fn = HtsOpNotImplemented; /* set_rejection_params_class_mlp */
  g_dispatch[1873].fn = HtsOpNotImplemented; /* add_sample_class_mlp */
  g_dispatch[1874].fn = HtsOpNotImplemented; /* get_regularization_params_class_mlp */
  g_dispatch[1875].fn = HtsOpNotImplemented; /* set_regularization_params_class_mlp */
  g_dispatch[1876].fn = HtsOpNotImplemented; /* get_params_class_mlp */
  g_dispatch[1877].fn = HtsOpNotImplemented; /* create_class_mlp */
  g_dispatch[1878].fn = HtsOpNotImplemented; /* deserialize_class_box */
  g_dispatch[1879].fn = HtsOpNotImplemented; /* serialize_class_box */
  g_dispatch[1880].fn = HtsOpNotImplemented; /* write_class_box */
  g_dispatch[1881].fn = HtsOpNotImplemented; /* set_class_box_param */
  g_dispatch[1882].fn = HtsOpNotImplemented; /* read_sampset */
  g_dispatch[1883].fn = HtsOpNotImplemented; /* read_class_box */
  g_dispatch[1884].fn = HtsOpNotImplemented; /* learn_sampset_box */
  g_dispatch[1885].fn = HtsOpNotImplemented; /* learn_class_box */
  g_dispatch[1886].fn = HtsOpNotImplemented; /* get_class_box_param */
  g_dispatch[1887].fn = HtsOpNotImplemented; /* clear_sampset */
  g_dispatch[1888].fn = HtsOpNotImplemented; /* close_class_box */
  g_dispatch[1889].fn = HtsOpNotImplemented; /* create_class_box */
  g_dispatch[1890].fn = HtsOpNotImplemented; /* descript_class_box */
  g_dispatch[1891].fn = HtsOpNotImplemented; /* test_sampset_box */
  g_dispatch[1892].fn = HtsOpNotImplemented; /* enquire_reject_class_box */
  g_dispatch[1893].fn = HtsOpNotImplemented; /* enquire_class_box */
  g_dispatch[1895].fn = HtsOpNotImplemented; /* convert_map_type */
  g_dispatch[1896].fn = HtsOpNotImplemented; /* vector_to_pose */
  g_dispatch[1897].fn = HtsOpNotImplemented; /* proj_hom_mat2d_to_pose */
  g_dispatch[1898].fn = HtsOpNotImplemented; /* radial_distortion_self_calibration */
  g_dispatch[1901].fn = HtsOpNotImplemented; /* stationary_camera_self_calibration */
  g_dispatch[1902].fn = HtsOpNotImplemented; /* get_rectangle_pose */
  g_dispatch[1903].fn = HtsOpNotImplemented; /* get_circle_pose */
  g_dispatch[1904].fn = HtsOpNotImplemented; /* radiometric_self_calibration */
  g_dispatch[1905].fn = HtsOpNotImplemented; /* map_image */
  g_dispatch[1906].fn = HtsOpNotImplemented; /* gen_radial_distortion_map */
  g_dispatch[1907].fn = HtsOpNotImplemented; /* gen_image_to_world_plane_map */
  g_dispatch[1908].fn = HtsOpNotImplemented; /* image_to_world_plane */
  g_dispatch[1909].fn = HtsOpNotImplemented; /* contour_to_world_plane_xld */
  g_dispatch[1910].fn = HtsOpNotImplemented; /* image_points_to_world_plane */
  g_dispatch[1911].fn = HtsOpNotImplemented; /* set_origin_pose */
  g_dispatch[1912].fn = HtsOpNotImplemented; /* hand_eye_calibration */
  g_dispatch[1913].fn = HtsOpNotImplemented; /* get_pose_type */
  g_dispatch[1914].fn = HtsOpNotImplemented; /* convert_pose_type */
  g_dispatch[1916].fn = HtsOpNotImplemented; /* change_radial_distortion_contours_xld */
  g_dispatch[1917].fn = HtsOpNotImplemented; /* change_radial_distortion_points */
  g_dispatch[1918].fn = HtsOpNotImplemented; /* change_radial_distortion_image */
  g_dispatch[1919].fn = HtsOpNotImplemented; /* change_radial_distortion_cam_par */
  g_dispatch[1920].fn = HtsOpNotImplemented; /* gen_caltab */
  g_dispatch[1921].fn = HtsOpNotImplemented; /* create_caltab */
  g_dispatch[1922].fn = HtsOpNotImplemented; /* caltab_points */
  g_dispatch[1923].fn = HtsOpNotImplemented; /* get_line_of_sight */
  g_dispatch[1926].fn = HtsOpNotImplemented; /* project_3d_point */
  g_dispatch[1930].fn = HtsOpNotImplemented; /* deserialize_cam_par */
  g_dispatch[1931].fn = HtsOpNotImplemented; /* serialize_cam_par */
  g_dispatch[1932].fn = HtsOpNotImplemented; /* deserialize_pose */
  g_dispatch[1933].fn = HtsOpNotImplemented; /* serialize_pose */
  g_dispatch[1934].fn = HtsOpNotImplemented; /* read_pose */
  g_dispatch[1935].fn = HtsOpNotImplemented; /* write_pose */
  g_dispatch[1936].fn = HtsOpNotImplemented; /* read_cam_par */
  g_dispatch[1937].fn = HtsOpNotImplemented; /* write_cam_par */
  g_dispatch[1938].fn = HtsOpNotImplemented; /* sim_caltab */
  g_dispatch[1939].fn = HtsOpNotImplemented; /* disp_caltab */
  g_dispatch[1940].fn = HtsOpNotImplemented; /* camera_calibration */
  g_dispatch[1941].fn = HtsOpNotImplemented; /* find_marks_and_pose */
  g_dispatch[1942].fn = HtsOpNotImplemented; /* find_caltab */
  g_dispatch[1944].fn = HtsOpNotImplemented; /* clear_camera_setup_model */
  g_dispatch[1945].fn = HtsOpNotImplemented; /* serialize_camera_setup_model */
  g_dispatch[1946].fn = HtsOpNotImplemented; /* deserialize_camera_setup_model */
  g_dispatch[1947].fn = HtsOpNotImplemented; /* write_camera_setup_model */
  g_dispatch[1948].fn = HtsOpNotImplemented; /* read_camera_setup_model */
  g_dispatch[1949].fn = HtsOpNotImplemented; /* get_camera_setup_param */
  g_dispatch[1950].fn = HtsOpNotImplemented; /* set_camera_setup_param */
  g_dispatch[1951].fn = HtsOpNotImplemented; /* set_camera_setup_cam_param */
  g_dispatch[1952].fn = HtsOpNotImplemented; /* create_camera_setup_model */
  g_dispatch[1954].fn = HtsOpNotImplemented; /* clear_calib_data */
  g_dispatch[1955].fn = HtsOpNotImplemented; /* deserialize_calib_data */
  g_dispatch[1956].fn = HtsOpNotImplemented; /* serialize_calib_data */
  g_dispatch[1957].fn = HtsOpNotImplemented; /* read_calib_data */
  g_dispatch[1958].fn = HtsOpNotImplemented; /* write_calib_data */
  g_dispatch[1959].fn = HtsOpNotImplemented; /* calibrate_hand_eye */
  g_dispatch[1960].fn = HtsOpNotImplemented; /* calibrate_cameras */
  g_dispatch[1961].fn = HtsOpNotImplemented; /* remove_calib_data */
  g_dispatch[1962].fn = HtsOpNotImplemented; /* set_calib_data */
  g_dispatch[1963].fn = HtsOpNotImplemented; /* find_calib_object */
  g_dispatch[1964].fn = HtsOpNotImplemented; /* remove_calib_data_observ */
  g_dispatch[1965].fn = HtsOpNotImplemented; /* get_calib_data_observ_contours */
  g_dispatch[1966].fn = HtsOpNotImplemented; /* get_calib_data_observ_pose */
  g_dispatch[1967].fn = HtsOpNotImplemented; /* set_calib_data_observ_pose */
  g_dispatch[1968].fn = HtsOpNotImplemented; /* get_calib_data_observ_points */
  g_dispatch[1969].fn = HtsOpNotImplemented; /* set_calib_data_observ_points */
  g_dispatch[1970].fn = HtsOpNotImplemented; /* query_calib_data_observ_indices */
  g_dispatch[1971].fn = HtsOpNotImplemented; /* get_calib_data */
  g_dispatch[1972].fn = HtsOpNotImplemented; /* set_calib_data_calib_object */
  g_dispatch[1973].fn = HtsOpNotImplemented; /* set_calib_data_cam_param */
  g_dispatch[1974].fn = HtsOpNotImplemented; /* create_calib_data */
  g_dispatch[1975].fn = HtsOpNotImplemented; /* get_bead_inspection_param */
  g_dispatch[1976].fn = HtsOpNotImplemented; /* set_bead_inspection_param */
  g_dispatch[1977].fn = HtsOpNotImplemented; /* apply_bead_inspection_model */
  g_dispatch[1978].fn = HtsOpNotImplemented; /* clear_bead_inspection_model */
  g_dispatch[1979].fn = HtsOpNotImplemented; /* create_bead_inspection_model */
  g_dispatch[1980].fn = HtsOpNotImplemented; /* deserialize_bar_code_model */
  g_dispatch[1981].fn = HtsOpNotImplemented; /* serialize_bar_code_model */
  g_dispatch[1982].fn = HtsOpNotImplemented; /* read_bar_code_model */
  g_dispatch[1983].fn = HtsOpNotImplemented; /* write_bar_code_model */
  g_dispatch[1984].fn = HtsOpNotImplemented; /* get_bar_code_object */
  g_dispatch[1985].fn = HtsOpNotImplemented; /* get_bar_code_result */
  g_dispatch[1986].fn = HtsOpNotImplemented; /* decode_bar_code_rectangle2 */
  g_dispatch[1987].fn = HtsOpNotImplemented; /* find_bar_code */
  g_dispatch[1988].fn = HtsOpNotImplemented; /* query_bar_code_params */
  g_dispatch[1989].fn = HtsOpNotImplemented; /* get_bar_code_param_specific */
  g_dispatch[1990].fn = HtsOpNotImplemented; /* get_bar_code_param */
  g_dispatch[1991].fn = HtsOpNotImplemented; /* set_bar_code_param_specific */
  g_dispatch[1992].fn = HtsOpNotImplemented; /* set_bar_code_param */
  g_dispatch[1994].fn = HtsOpNotImplemented; /* clear_bar_code_model */
  g_dispatch[1995].fn = HtsOpNotImplemented; /* create_bar_code_model */
  g_dispatch[1996].fn = HtsOpNotImplemented; /* close_bg_esti */
  g_dispatch[1997].fn = HtsOpNotImplemented; /* give_bg_esti */
  g_dispatch[1998].fn = HtsOpNotImplemented; /* update_bg_esti */
  g_dispatch[1999].fn = HtsOpNotImplemented; /* run_bg_esti */
  g_dispatch[2000].fn = HtsOpNotImplemented; /* get_bg_esti_params */
  g_dispatch[2001].fn = HtsOpNotImplemented; /* set_bg_esti_params */
  g_dispatch[2002].fn = HtsOpNotImplemented; /* create_bg_esti */
  g_dispatch[2004].fn = HtsOpNotImplemented; /* control_io_channel */
  g_dispatch[2005].fn = HtsOpNotImplemented; /* write_io_channel */
  g_dispatch[2006].fn = HtsOpNotImplemented; /* read_io_channel */
  g_dispatch[2007].fn = HtsOpNotImplemented; /* set_io_channel_param */
  g_dispatch[2008].fn = HtsOpNotImplemented; /* get_io_channel_param */
  g_dispatch[2009].fn = HtsOpNotImplemented; /* close_io_channel */
  g_dispatch[2010].fn = HtsOpNotImplemented; /* open_io_channel */
  g_dispatch[2011].fn = HtsOpNotImplemented; /* query_io_device */
  g_dispatch[2012].fn = HtsOpNotImplemented; /* control_io_device */
  g_dispatch[2013].fn = HtsOpNotImplemented; /* set_io_device_param */
  g_dispatch[2014].fn = HtsOpNotImplemented; /* get_io_device_param */
  g_dispatch[2015].fn = HtsOpNotImplemented; /* close_io_device */
  g_dispatch[2016].fn = HtsOpNotImplemented; /* open_io_device */
  g_dispatch[2017].fn = HtsOpNotImplemented; /* control_io_interface */
  g_dispatch[2018].fn = HtsOpNotImplemented; /* query_io_interface */
  g_dispatch[2019].fn = HtsOpNotImplemented; /* get_framegrabber_param */
  g_dispatch[2020].fn = HtsOpNotImplemented; /* set_framegrabber_param */
  g_dispatch[2021].fn = HtsOpNotImplemented; /* get_framegrabber_callback */
  g_dispatch[2022].fn = HtsOpNotImplemented; /* set_framegrabber_callback */
  g_dispatch[2023].fn = HtsOpNotImplemented; /* grab_data_async */
  g_dispatch[2024].fn = HtsOpNotImplemented; /* grab_data */
  g_dispatch[2025].fn = HtsOpNotImplemented; /* grab_image_async */
  g_dispatch[2026].fn = HtsOpNotImplemented; /* grab_image_start */
  g_dispatch[2028].fn = HtsOpNotImplemented; /* info_framegrabber */
  g_dispatch[2032].fn = HtsOpNotImplemented; /* get_framegrabber_lut */
  g_dispatch[2033].fn = HtsOpNotImplemented; /* set_framegrabber_lut */
  g_dispatch[2034].fn = HtsOpNotImplemented; /* add_scene_3d_label */
  g_dispatch[2035].fn = HtsOpNotImplemented; /* remove_scene_3d_label */
  g_dispatch[2036].fn = HtsOpNotImplemented; /* set_scene_3d_label_param */
  g_dispatch[2037].fn = HtsOpNotImplemented; /* add_texture_inspection_model_image */
  g_dispatch[2038].fn = HtsOpNotImplemented; /* apply_texture_inspection_model */
  g_dispatch[2039].fn = HtsOpNotImplemented; /* bilateral_filter */
  g_dispatch[2040].fn = HtsOpNotImplemented; /* clear_ocr_class_cnn */
  g_dispatch[2041].fn = HtsOpNotImplemented; /* clear_texture_inspection_model */
  g_dispatch[2042].fn = HtsOpNotImplemented; /* clear_texture_inspection_result */
  g_dispatch[2045].fn = HtsOpNotImplemented; /* create_texture_inspection_model */
  g_dispatch[2046].fn = HtsOpNotImplemented; /* deserialize_dual_quat */
  g_dispatch[2047].fn = HtsOpNotImplemented; /* deserialize_ocr_class_cnn */
  g_dispatch[2048].fn = HtsOpNotImplemented; /* deserialize_texture_inspection_model */
  g_dispatch[2050].fn = HtsOpNotImplemented; /* do_ocr_multi_class_cnn */
  g_dispatch[2051].fn = HtsOpNotImplemented; /* do_ocr_single_class_cnn */
  g_dispatch[2052].fn = HtsOpNotImplemented; /* do_ocr_word_cnn */
  g_dispatch[2054].fn = HtsOpNotImplemented; /* dual_quat_conjugate */
  g_dispatch[2055].fn = HtsOpNotImplemented; /* dual_quat_interpolate */
  g_dispatch[2056].fn = HtsOpNotImplemented; /* dual_quat_normalize */
  g_dispatch[2057].fn = HtsOpNotImplemented; /* dual_quat_to_hom_mat3d */
  g_dispatch[2059].fn = HtsOpNotImplemented; /* dual_quat_to_screw */
  g_dispatch[2060].fn = HtsOpNotImplemented; /* dual_quat_trans_line_3d */
  g_dispatch[2061].fn = HtsOpNotImplemented; /* edges_object_model_3d */
  g_dispatch[2062].fn = HtsOpNotImplemented; /* find_ncc_models */
  g_dispatch[2063].fn = HtsOpNotImplemented; /* find_surface_model_image */
  g_dispatch[2065].fn = HtsOpNotImplemented; /* get_ncc_model_region */
  g_dispatch[2066].fn = HtsOpNotImplemented; /* get_params_ocr_class_cnn */
  g_dispatch[2067].fn = HtsOpNotImplemented; /* get_rgba */
  g_dispatch[2068].fn = HtsOpNotImplemented; /* get_stereo_model_object_model_3d */
  g_dispatch[2069].fn = HtsOpNotImplemented; /* get_texture_inspection_model_image */
  g_dispatch[2070].fn = HtsOpNotImplemented; /* get_texture_inspection_model_param */
  g_dispatch[2071].fn = HtsOpNotImplemented; /* get_texture_inspection_result_object */
  g_dispatch[2072].fn = HtsOpNotImplemented; /* guided_filter */
  g_dispatch[2073].fn = HtsOpNotImplemented; /* interleave_channels */
  g_dispatch[2075].fn = HtsOpNotImplemented; /* query_params_ocr_class_cnn */
  g_dispatch[2076].fn = HtsOpNotImplemented; /* read_ocr_class_cnn */
  g_dispatch[2077].fn = HtsOpNotImplemented; /* read_texture_inspection_model */
  g_dispatch[2078].fn = HtsOpNotImplemented; /* refine_surface_model_pose_image */
  g_dispatch[2079].fn = HtsOpNotImplemented; /* remove_texture_inspection_model_image */
  g_dispatch[2080].fn = HtsOpNotImplemented; /* screw_to_dual_quat */
  g_dispatch[2081].fn = HtsOpNotImplemented; /* segment_image_mser */
  g_dispatch[2086].fn = HtsOpNotImplemented; /* serialize_dual_quat */
  g_dispatch[2087].fn = HtsOpNotImplemented; /* serialize_ocr_class_cnn */
  g_dispatch[2088].fn = HtsOpNotImplemented; /* serialize_texture_inspection_model */
  g_dispatch[2090].fn = HtsOpNotImplemented; /* set_rgba */
  g_dispatch[2091].fn = HtsOpNotImplemented; /* set_surface_model_param */
  g_dispatch[2092].fn = HtsOpNotImplemented; /* set_texture_inspection_model_param */
  g_dispatch[2093].fn = HtsOpNotImplemented; /* train_texture_inspection_model */
  g_dispatch[2094].fn = HtsOpNotImplemented; /* write_texture_inspection_model */
  g_dispatch[2095].fn = HtsOpNotImplemented; /* uncalibrated_photometric_stereo */
  g_dispatch[2096].fn = HtsOpNotImplemented; /* apply_dl_classifier */
  g_dispatch[2097].fn = HtsOpNotImplemented; /* clear_dl_classifier */
  g_dispatch[2098].fn = HtsOpNotImplemented; /* clear_dl_classifier_result */
  g_dispatch[2099].fn = HtsOpNotImplemented; /* clear_dl_classifier_train_result */
  g_dispatch[2100].fn = HtsOpNotImplemented; /* clear_structured_light_model */
  g_dispatch[2101].fn = HtsOpNotImplemented; /* create_structured_light_model */
  g_dispatch[2102].fn = HtsOpNotImplemented; /* decode_structured_light_pattern */
  g_dispatch[2103].fn = HtsOpNotImplemented; /* deserialize_dl_classifier */
  g_dispatch[2104].fn = HtsOpNotImplemented; /* deserialize_structured_light_model */
  g_dispatch[2105].fn = HtsOpNotImplemented; /* distance_cc_min_points */
  g_dispatch[2106].fn = HtsOpNotImplemented; /* fuse_object_model_3d */
  g_dispatch[2107].fn = HtsOpNotImplemented; /* gen_structured_light_pattern */
  g_dispatch[2108].fn = HtsOpNotImplemented; /* get_dl_classifier_param */
  g_dispatch[2109].fn = HtsOpNotImplemented; /* get_dl_classifier_result */
  g_dispatch[2110].fn = HtsOpNotImplemented; /* get_dl_classifier_train_result */
  g_dispatch[2111].fn = HtsOpNotImplemented; /* get_structured_light_model_param */
  g_dispatch[2112].fn = HtsOpNotImplemented; /* get_structured_light_object */
  g_dispatch[2116].fn = HtsOpNotImplemented; /* read_dl_classifier */
  g_dispatch[2117].fn = HtsOpNotImplemented; /* read_structured_light_model */
  g_dispatch[2120].fn = HtsOpNotImplemented; /* serialize_dl_classifier */
  g_dispatch[2121].fn = HtsOpNotImplemented; /* serialize_structured_light_model */
  g_dispatch[2122].fn = HtsOpNotImplemented; /* set_dl_classifier_param */
  g_dispatch[2123].fn = HtsOpNotImplemented; /* set_operator_timeout */
  g_dispatch[2124].fn = HtsOpNotImplemented; /* set_structured_light_model_param */
  g_dispatch[2125].fn = HtsOpNotImplemented; /* train_dl_classifier_batch */
  g_dispatch[2126].fn = HtsOpNotImplemented; /* write_dl_classifier */
  g_dispatch[2127].fn = HtsOpNotImplemented; /* write_structured_light_model */
  g_dispatch[2140].fn = HtsOpNotImplemented; /* apply_dl_model */
  g_dispatch[2141].fn = HtsOpNotImplemented; /* clear_dl_model */
  g_dispatch[2144].fn = HtsOpNotImplemented; /* create_dl_model_detection */
  g_dispatch[2145].fn = HtsOpNotImplemented; /* deserialize_dl_model */
  g_dispatch[2150].fn = HtsOpNotImplemented; /* get_dl_model_param */
  g_dispatch[2155].fn = HtsOpNotImplemented; /* interrupt_operator */
  g_dispatch[2157].fn = HtsOpNotImplemented; /* read_dl_model */
  g_dispatch[2160].fn = HtsOpNotImplemented; /* send_key_press_event */
  g_dispatch[2161].fn = HtsOpNotImplemented; /* send_key_release_event */
  g_dispatch[2162].fn = HtsOpNotImplemented; /* serialize_dl_model */
  g_dispatch[2165].fn = HtsOpNotImplemented; /* set_dl_model_param */
  g_dispatch[2166].fn = HtsOpNotImplemented; /* train_dl_model_batch */
  g_dispatch[2168].fn = HtsOpNotImplemented; /* write_dl_model */
  g_dispatch[2170].fn = HtsOpNotImplemented; /* area_intersection_rectangle2 */
  g_dispatch[2172].fn = HtsOpNotImplemented; /* get_shape_model_clutter */
  g_dispatch[2174].fn = HtsOpNotImplemented; /* set_shape_model_clutter */
  g_dispatch[2175].fn = HtsOpNotImplemented; /* find_box_3d */
  g_dispatch[2176].fn = HtsOpNotImplemented; /* fread_bytes */
  g_dispatch[2177].fn = HtsOpNotImplemented; /* fwrite_bytes */
  g_dispatch[2178].fn = HtsOpNotImplemented; /* gen_dl_model_heatmap */
  g_dispatch[2179].fn = HtsOpNotImplemented; /* read_image_metadata */
  g_dispatch[2181].fn = HtsOpNotImplemented; /* remove_object_model_3d_attrib */
  g_dispatch[2182].fn = HtsOpNotImplemented; /* remove_object_model_3d_attrib_mod */
  g_dispatch[2183].fn = HtsOpNotImplemented; /* train_dl_model_anomaly_dataset */
  g_dispatch[2184].fn = HtsOpNotImplemented; /* watersheds_marker */
  g_dispatch[2185].fn = HtsOpNotImplemented; /* write_image_metadata */
  g_dispatch[2198].fn = HtsOpNotImplemented; /* adapt_shape_model_high_noise */
  g_dispatch[2199].fn = HtsOpNotImplemented; /* add_dl_pruning_batch */
  g_dispatch[2200].fn = HtsOpNotImplemented; /* apply_deep_ocr */
  g_dispatch[2201].fn = HtsOpNotImplemented; /* create_deep_ocr */
  g_dispatch[2202].fn = HtsOpNotImplemented; /* create_dl_pruning */
  g_dispatch[2203].fn = HtsOpNotImplemented; /* crop_rectangle2 */
  g_dispatch[2204].fn = HtsOpNotImplemented; /* gen_dl_pruned_model */
  g_dispatch[2205].fn = HtsOpNotImplemented; /* get_deep_ocr_param */
  g_dispatch[2206].fn = HtsOpNotImplemented; /* get_dl_device_param */
  g_dispatch[2207].fn = HtsOpNotImplemented; /* get_dl_pruning_param */
  g_dispatch[2208].fn = HtsOpNotImplemented; /* query_available_dl_devices */
  g_dispatch[2209].fn = HtsOpNotImplemented; /* read_deep_ocr */
  g_dispatch[2210].fn = HtsOpNotImplemented; /* set_deep_ocr_param */
  g_dispatch[2211].fn = HtsOpNotImplemented; /* set_dl_pruning_param */
  g_dispatch[2212].fn = HtsOpNotImplemented; /* write_deep_ocr */
  g_dispatch[2213].fn = HtsOpNotImplemented; /* optimize_dl_model_for_inference */
  g_dispatch[2214].fn = HtsOpNotImplemented; /* set_dl_device_param */
  g_dispatch[2215].fn = HtsOpNotImplemented; /* create_dl_layer_activation */
  g_dispatch[2216].fn = HtsOpNotImplemented; /* create_dl_layer_batch_normalization */
  g_dispatch[2217].fn = HtsOpNotImplemented; /* create_dl_layer_class_id_conversion */
  g_dispatch[2218].fn = HtsOpNotImplemented; /* create_dl_layer_concat */
  g_dispatch[2219].fn = HtsOpNotImplemented; /* create_dl_layer_convolution */
  g_dispatch[2220].fn = HtsOpNotImplemented; /* create_dl_layer_dense */
  g_dispatch[2221].fn = HtsOpNotImplemented; /* create_dl_layer_depth_max */
  g_dispatch[2222].fn = HtsOpNotImplemented; /* create_dl_layer_dropout */
  g_dispatch[2223].fn = HtsOpNotImplemented; /* create_dl_layer_elementwise */
  g_dispatch[2224].fn = HtsOpNotImplemented; /* create_dl_layer_input */
  g_dispatch[2225].fn = HtsOpNotImplemented; /* create_dl_layer_loss_cross_entropy */
  g_dispatch[2226].fn = HtsOpNotImplemented; /* create_dl_layer_loss_ctc */
  g_dispatch[2227].fn = HtsOpNotImplemented; /* create_dl_layer_loss_distance */
  g_dispatch[2228].fn = HtsOpNotImplemented; /* create_dl_layer_loss_focal */
  g_dispatch[2229].fn = HtsOpNotImplemented; /* create_dl_layer_loss_huber */
  g_dispatch[2230].fn = HtsOpNotImplemented; /* create_dl_layer_lrn */
  g_dispatch[2231].fn = HtsOpNotImplemented; /* create_dl_layer_pooling */
  g_dispatch[2232].fn = HtsOpNotImplemented; /* create_dl_layer_reshape */
  g_dispatch[2233].fn = HtsOpNotImplemented; /* create_dl_layer_softmax */
  g_dispatch[2234].fn = HtsOpNotImplemented; /* create_dl_layer_transposed_convolution */
  g_dispatch[2235].fn = HtsOpNotImplemented; /* create_dl_layer_zoom_factor */
  g_dispatch[2236].fn = HtsOpNotImplemented; /* create_dl_layer_zoom_size */
  g_dispatch[2237].fn = HtsOpNotImplemented; /* create_dl_layer_zoom_to_layer_size */
  g_dispatch[2238].fn = HtsOpNotImplemented; /* create_dl_model */
  g_dispatch[2239].fn = HtsOpNotImplemented; /* create_generic_shape_model */
  g_dispatch[2240].fn = HtsOpNotImplemented; /* find_generic_shape_model */
  g_dispatch[2241].fn = HtsOpNotImplemented; /* get_dl_layer_param */
  g_dispatch[2242].fn = HtsOpNotImplemented; /* get_dl_model_layer */
  g_dispatch[2243].fn = HtsOpNotImplemented; /* get_dl_model_layer_activations */
  g_dispatch[2244].fn = HtsOpNotImplemented; /* get_dl_model_layer_gradients */
  g_dispatch[2245].fn = HtsOpNotImplemented; /* get_dl_model_layer_param */
  g_dispatch[2246].fn = HtsOpNotImplemented; /* get_dl_model_layer_weights */
  g_dispatch[2247].fn = HtsOpNotImplemented; /* get_generic_shape_model_param */
  g_dispatch[2248].fn = HtsOpNotImplemented; /* get_generic_shape_model_result */
  g_dispatch[2249].fn = HtsOpNotImplemented; /* get_generic_shape_model_result_object */
  g_dispatch[2250].fn = HtsOpNotImplemented; /* load_dl_model_weights */
  g_dispatch[2251].fn = HtsOpNotImplemented; /* set_dl_model_layer_param */
  g_dispatch[2252].fn = HtsOpNotImplemented; /* set_dl_model_layer_weights */
  g_dispatch[2253].fn = HtsOpNotImplemented; /* set_generic_shape_model_object */
  g_dispatch[2254].fn = HtsOpNotImplemented; /* set_generic_shape_model_param */
  g_dispatch[2255].fn = HtsOpNotImplemented; /* train_generic_shape_model */
  g_dispatch[2257].fn = HtsOpNotImplemented; /* distance_point_line */
  g_dispatch[2258].fn = HtsOpNotImplemented; /* distance_point_pluecker_line */
  g_dispatch[2259].fn = HtsOpNotImplemented; /* get_generic_shape_model_object */
  g_dispatch[2261].fn = HtsOpNotImplemented; /* pluecker_line_to_point_direction */
  g_dispatch[2262].fn = HtsOpNotImplemented; /* pluecker_line_to_points */
  g_dispatch[2263].fn = HtsOpNotImplemented; /* point_direction_to_pluecker_line */
  g_dispatch[2264].fn = HtsOpNotImplemented; /* point_pluecker_line_to_hom_mat3d */
  g_dispatch[2265].fn = HtsOpNotImplemented; /* points_to_pluecker_line */
  g_dispatch[2267].fn = HtsOpNotImplemented; /* create_dl_layer_permutation */
  g_dispatch[2268].fn = HtsOpNotImplemented; /* dual_quat_trans_point_3d */
  g_dispatch[2269].fn = HtsOpNotImplemented; /* equ_histo_image_rect */
  g_dispatch[2270].fn = HtsOpNotImplemented; /* get_measure_param */
  g_dispatch[2271].fn = HtsOpNotImplemented; /* mean_image_shape */
  g_dispatch[2273].fn = HtsOpNotImplemented; /* compare_memory_block */
  g_dispatch[2274].fn = HtsOpNotImplemented; /* create_dl_layer_depth_to_space */
  g_dispatch[2275].fn = HtsOpNotImplemented; /* create_dl_layer_identity */
  g_dispatch[2276].fn = HtsOpNotImplemented; /* create_memory_block_extern */
  g_dispatch[2277].fn = HtsOpNotImplemented; /* create_memory_block_extern_copy */
  g_dispatch[2278].fn = HtsOpNotImplemented; /* decrypt_serialized_item */
  g_dispatch[2279].fn = HtsOpNotImplemented; /* encrypt_serialized_item */
  g_dispatch[2280].fn = HtsOpNotImplemented; /* get_memory_block_ptr */
  g_dispatch[2281].fn = HtsOpNotImplemented; /* image_to_memory_block */
  g_dispatch[2282].fn = HtsOpNotImplemented; /* memory_block_to_image */
  g_dispatch[2283].fn = HtsOpNotImplemented; /* read_encrypted_item */
  g_dispatch[2284].fn = HtsOpNotImplemented; /* read_memory_block */
  g_dispatch[2287].fn = HtsOpNotImplemented; /* write_encrypted_item */
  g_dispatch[2288].fn = HtsOpNotImplemented; /* write_memory_block */
  g_dispatch[2289].fn = HtsOpNotImplemented; /* add_image_border */
  g_dispatch[2290].fn = HtsOpNotImplemented; /* apply_deep_counting_model */
  g_dispatch[2291].fn = HtsOpNotImplemented; /* create_deep_counting_model */
  g_dispatch[2292].fn = HtsOpNotImplemented; /* create_dl_layer_matmul */
  g_dispatch[2293].fn = HtsOpNotImplemented; /* get_deep_counting_model_param */
  g_dispatch[2294].fn = HtsOpNotImplemented; /* prepare_deep_counting_model */
  g_dispatch[2295].fn = HtsOpNotImplemented; /* read_deep_counting_model */
  g_dispatch[2296].fn = HtsOpNotImplemented; /* set_deep_counting_model_param */
  g_dispatch[2297].fn = HtsOpNotImplemented; /* write_deep_counting_model */
  g_dispatch[2298].fn = HtsOpNotImplemented; /* create_dl_layer_reduce */
  g_dispatch[2299].fn = HtsOpNotImplemented; /* reconstruct_surface_structured_light */
  g_dispatch[2300].fn = HtsOpNotImplemented; /* intersection_region_contour_xld */
  g_dispatch[2304].fn = HtsOpNotImplemented; /* apply_deep_matching_3d */
  g_dispatch[2305].fn = HtsOpNotImplemented; /* fit_dl_out_of_distribution */
  g_dispatch[2306].fn = HtsOpNotImplemented; /* get_deep_matching_3d_param */
  g_dispatch[2307].fn = HtsOpNotImplemented; /* read_deep_matching_3d */
  g_dispatch[2308].fn = HtsOpNotImplemented; /* set_deep_matching_3d_param */
  g_dispatch[2309].fn = HtsOpNotImplemented; /* test_region_points */
  g_dispatch[2311].fn = HtsOpNotImplemented; /* write_deep_matching_3d */


  /* image domain: threshold (453), get_region_runs (635) */
  g_dispatch[453].fn = HtsOpThreshold;
  g_dispatch[453].status = 1;
  g_dispatch[635].fn = HtsOpGetRegionRuns;
  g_dispatch[633].fn = HtsOpGetRegionPoints;      g_dispatch[633].status = 1;
  g_dispatch[558].fn = HtsOpCreateEvent;           g_dispatch[558].status = 1;
  g_dispatch[555].fn = HtsOpSignalEvent;           g_dispatch[555].status = 1;
  g_dispatch[557].fn = HtsOpWaitEvent;             g_dispatch[557].status = 1;
  g_dispatch[556].fn = HtsOpTryWaitEvent;          g_dispatch[556].status = 1;
  g_dispatch[554].fn = HtsOpClearEvent;            g_dispatch[554].status = 1;
  g_dispatch[560].fn = HtsOpClearMutex;            g_dispatch[560].status = 1;
  g_dispatch[561].fn = HtsOpUnlockMutex;           g_dispatch[561].status = 1;
  g_dispatch[562].fn = HtsOpTryLockMutex;          g_dispatch[562].status = 1;
  g_dispatch[563].fn = HtsOpLockMutex;             g_dispatch[563].status = 1;
  g_dispatch[564].fn = HtsOpCreateMutex;           g_dispatch[564].status = 1;
  g_dispatch[1143].fn = HtsOpChangeDomain;         g_dispatch[1143].status = 1;
  g_dispatch[577].fn = HtsOpOverpaintRegion;       g_dispatch[577].status = 1;
  g_dispatch[1407].fn = HtsOpMedianImage;          g_dispatch[1407].status = 1;
  g_dispatch[635].status = 1;
  g_dispatch[607].fn = HtsOpGenImageConst;
  g_dispatch[607].status = 1;

  /* system domain: get_system (320), set_system (317), count_seconds (323),
     get_error_text (322), get_current_hthread_id (2146) */
  g_dispatch[320].fn = HtsOpGetSystem;
  g_dispatch[320].status = 1;
  g_dispatch[2154].fn = HtsOpGetSystemInfo;
  g_dispatch[344].fn = HtsOpGetExtendedErrorInfo;
  g_dispatch[2154].status = 1;
  /* reset_obj_db (319) tears the whole object database down, which this tree
     has no equivalent for -- objects are released by the handle layer instead.
     The shipped entry point still has to answer, because HDevelop calls it
     while starting up, so it is registered as a no-op that reports success. */
  g_dispatch[319].fn = HtsOpResetObjDb;           g_dispatch[319].status = 1;
  g_dispatch[317].fn = HtsOpSetSystem;
  g_dispatch[317].status = 1;
  g_dispatch[323].fn = HtsOpCountSeconds;
  g_dispatch[323].status = 1;
  g_dispatch[322].fn = HtsOpGetErrorText;
  g_dispatch[322].status = 1;
  g_dispatch[2146].fn = HtsOpGetCurrentHthreadId;
  g_dispatch[2146].status = 1;
  g_dispatch[1117].fn = HtsOpGetKeywords;
  g_dispatch[1117].status = 1;

  /* container domain: dict (2142..2266) and the generic handle operators
     (2128..2153). The handle layer keeps the payloads alive. */
  g_dispatch[2142].fn = HtsOpCopyDict;
  g_dispatch[2142].status = 1;
  g_dispatch[2143].fn = HtsOpCreateDict;
  g_dispatch[2143].status = 1;
  g_dispatch[2147].fn = HtsOpGetDictObject;
  g_dispatch[2147].status = 1;
  g_dispatch[2148].fn = HtsOpGetDictParam;
  g_dispatch[2148].status = 1;
  g_dispatch[2149].fn = HtsOpGetDictTuple;
  g_dispatch[2149].status = 1;
  g_dispatch[2156].fn = HtsOpReadDict;
  g_dispatch[2156].status = 1;
  g_dispatch[2159].fn = HtsOpRemoveDictKey;
  g_dispatch[2159].status = 1;
  g_dispatch[2163].fn = HtsOpSetDictObject;
  g_dispatch[2163].status = 1;
  g_dispatch[2164].fn = HtsOpSetDictTuple;
  g_dispatch[2164].status = 1;
  g_dispatch[2167].fn = HtsOpWriteDict;
  g_dispatch[2167].status = 1;
  g_dispatch[2256].fn = HtsOpDictToJson;
  g_dispatch[2256].status = 1;
  g_dispatch[2260].fn = HtsOpJsonToDict;
  g_dispatch[2260].status = 1;
  g_dispatch[2266].fn = HtsOpSetDictTupleAt;
  g_dispatch[2266].status = 1;

  g_dispatch[2128].fn = HtsOpClearHandle;
  g_dispatch[2128].status = 1;
  g_dispatch[2129].fn = HtsOpDeserializeHandle;
  g_dispatch[2129].status = 1;
  g_dispatch[2130].fn = HtsOpHandleToInteger;
  g_dispatch[2130].status = 1;
  g_dispatch[2131].fn = HtsOpIntegerToHandle;
  g_dispatch[2131].status = 1;
  g_dispatch[2132].fn = HtsOpSerializeHandle;
  g_dispatch[2132].status = 1;
  g_dispatch[2137].fn = HtsOpTupleIsValidHandle;
  g_dispatch[2137].status = 1;
  g_dispatch[2151].fn = HtsOpGetHandleObject;
  g_dispatch[2151].status = 1;
  g_dispatch[2152].fn = HtsOpGetHandleParam;
  g_dispatch[2152].status = 1;
  g_dispatch[2153].fn = HtsOpGetHandleTuple;
  g_dispatch[2153].status = 1;

  /* message (a dict with a kind tag) and the message queue. The shipped runtime
     keeps the message accessors in container/CDict.c and the queue in
     system/CMessageQueue.c -- see tools/op_strings.py. */
  g_dispatch[528].fn = HtsOpGetMessageQueueParam;
  g_dispatch[528].status = 1;
  g_dispatch[529].fn = HtsOpSetMessageQueueParam;
  g_dispatch[529].status = 1;
  g_dispatch[530].fn = HtsOpDequeueMessage;
  g_dispatch[530].status = 1;
  g_dispatch[531].fn = HtsOpEnqueueMessage;
  g_dispatch[531].status = 1;
  g_dispatch[532].fn = HtsOpClearMessageQueue;
  g_dispatch[532].status = 1;
  g_dispatch[533].fn = HtsOpCreateMessageQueue;
  g_dispatch[533].status = 1;
  g_dispatch[534].fn = HtsOpGetMessageParam;
  g_dispatch[534].status = 1;
  g_dispatch[535].fn = HtsOpSetMessageParam;
  g_dispatch[535].status = 1;
  g_dispatch[536].fn = HtsOpGetMessageObj;
  g_dispatch[536].status = 1;
  g_dispatch[537].fn = HtsOpSetMessageObj;
  g_dispatch[537].status = 1;
  g_dispatch[538].fn = HtsOpGetMessageTuple;
  g_dispatch[538].status = 1;
  g_dispatch[539].fn = HtsOpSetMessageTuple;
  g_dispatch[539].status = 1;
  g_dispatch[540].fn = HtsOpClearMessage;
  g_dispatch[540].status = 1;
  g_dispatch[541].fn = HtsOpCreateMessage;
  g_dispatch[541].status = 1;
  g_dispatch[2158].fn = HtsOpReadMessage;
  g_dispatch[2158].status = 1;
  g_dispatch[2169].fn = HtsOpWriteMessage;
  g_dispatch[2169].status = 1;

  /* P4.2 image access */
  g_dispatch[627].fn = HtsOpGetImageSize;
  g_dispatch[627].status = 1;
  g_dispatch[630].fn = HtsOpGetGrayval;
  g_dispatch[1649].fn = HtsOpWriteImage;            g_dispatch[1649].status = 1;
  g_dispatch[1652].fn = HtsOpReadImage;
  g_dispatch[1772].fn = HtsOpCreateDataCode2DModel; g_dispatch[1772].status = 1;
  g_dispatch[1762].fn = HtsOpFindDataCode2D;       g_dispatch[1762].status = 1;
  g_dispatch[820].fn = HtsOpCreateMetrologyModel;  g_dispatch[820].status = 1;
  g_dispatch[819].fn = HtsOpSetMetrologyModelImageSize; g_dispatch[819].status = 1;
  g_dispatch[815].fn = HtsOpAddMetrologyObjectCircleMeasure; g_dispatch[815].status = 1;
  g_dispatch[804].fn = HtsOpApplyMetrologyModel;   g_dispatch[804].status = 1;
  g_dispatch[802].fn = HtsOpGetMetrologyObjectResult; g_dispatch[802].status = 1;
  g_dispatch[803].fn = HtsOpGetMetrologyObjectMeasures; g_dispatch[803].status = 1;
  g_dispatch[817].fn = HtsOpClearMetrologyModel;   g_dispatch[817].status = 1;
  g_dispatch[34].fn = HtsOpGenCircleContourXld;    g_dispatch[34].status = 1;
  g_dispatch[626].fn = HtsOpGetImageType;
  g_dispatch[1148].fn = HtsOpGetDomain;
  g_dispatch[1146].fn = HtsOpReduceDomain;
  g_dispatch[618].fn = HtsOpGenEmptyRegion;       g_dispatch[618].status = 1;
  g_dispatch[587].fn = HtsOpSelectObj;
  g_dispatch[588].fn = HtsOpCompareObj;
  g_dispatch[2115].fn = HtsOpInsertObj;
  g_dispatch[2118].fn = HtsOpRemoveObj;
  g_dispatch[2119].fn = HtsOpReplaceObj;
  g_dispatch[1131].fn = HtsOpDecompose3;
  g_dispatch[315].fn = HtsOpWaitSeconds;
  g_dispatch[611].fn = HtsOpGenCircle;
  g_dispatch[602].fn = HtsOpGenRectangle2;
  g_dispatch[1601].fn = HtsOpScaleImage;
  /* f1 file IO (source/hlib/file/fileio.c) */
  g_dispatch[1632].fn = HtsOpCopyFile;
  g_dispatch[1635].fn = HtsOpRemoveDir;
  g_dispatch[1636].fn = HtsOpMakeDir;
  g_dispatch[1637].fn = HtsOpListFiles;
  g_dispatch[1638].fn = HtsOpDeleteFile;
  g_dispatch[1639].fn = HtsOpFileExists;
  g_dispatch[1653].fn = HtsOpOpenFile;
  g_dispatch[1654].fn = HtsOpFWriteString;
  g_dispatch[1655].fn = HtsOpFReadLine;
  g_dispatch[1656].fn = HtsOpFReadString;
  g_dispatch[1657].fn = HtsOpFReadChar;
  g_dispatch[1658].fn = HtsOpFNewLine;
  g_dispatch[1659].fn = HtsOpCloseFile;
  g_dispatch[777].fn = HtsOpDilationCircle;
  g_dispatch[771].fn = HtsOpErosionCircle;
  g_dispatch[766].fn = HtsOpOpeningCircle;
  g_dispatch[761].fn = HtsOpClosingCircle;
  g_dispatch[776].fn = HtsOpDilationRectangle1;
  g_dispatch[770].fn = HtsOpErosionRectangle1;
  g_dispatch[765].fn = HtsOpOpeningRectangle1;
  g_dispatch[759].fn = HtsOpClosingRectangle1;
  g_dispatch[779].fn = HtsOpDilation1;
  g_dispatch[773].fn = HtsOpErosion1;
  g_dispatch[778].fn = HtsOpDilation2;
  g_dispatch[772].fn = HtsOpErosion2;
  g_dispatch[767].fn = HtsOpOpening;
  g_dispatch[762].fn = HtsOpClosing;
  g_dispatch[493].fn = HtsOpIntersection;
  g_dispatch[503].fn = HtsOpDifference;
  g_dispatch[495].fn = HtsOpFillUp;
  g_dispatch[449].fn = HtsOpBinaryThreshold;
  g_dispatch[1746].fn = HtsOpIntensity;
  g_dispatch[1696].fn = HtsOpRegionFeatures;
  g_dispatch[489].fn  = HtsOpMirrorRegion;
  g_dispatch[739].fn  = HtsOpTransposeRegion;
  g_dispatch[490].fn  = HtsOpZoomRegion;
  g_dispatch[609].fn  = HtsOpGenEllipse;
  g_dispatch[488].fn  = HtsOpAffineTransRegion;
  g_dispatch[1459].fn = HtsOpGrayOpeningRect;
  g_dispatch[1458].fn = HtsOpGrayClosingRect;
  g_dispatch[783].fn  = HtsOpGrayOpening;
  g_dispatch[782].fn  = HtsOpGrayClosing;
  g_dispatch[1454].fn = HtsOpGrayOpeningShape;
  g_dispatch[1453].fn = HtsOpGrayClosingShape;
  g_dispatch[576].fn  = HtsOpPaintRegion;
  g_dispatch[612].fn  = HtsOpGenCheckerRegion;
  g_dispatch[628].fn  = HtsOpGetImageTime;
  g_dispatch[496].fn  = HtsOpFillUpShape;
  g_dispatch[1711].fn = HtsOpHammingDistance;
  g_dispatch[497].fn  = HtsOpExpandRegion;
  g_dispatch[1695].fn = HtsOpSelectShapeProto;
  g_dispatch[1710].fn = HtsOpHammingDistanceNorm;
  g_dispatch[1759].fn = HtsOpGrayProjections;
  g_dispatch[1749].fn = HtsOpGrayHistoAbs;
  g_dispatch[1750].fn = HtsOpGrayHisto;
  g_dispatch[472].fn  = HtsOpAutoThreshold;
  g_dispatch[1458].fn = HtsOpGrayClosingRect;
  g_dispatch[736].fn = HtsOpBoundary;
  g_dispatch[736].status = 1;
  g_dispatch[754].fn = HtsOpTopHat;
  g_dispatch[754].status = 1;
  g_dispatch[753].fn = HtsOpBottomHat;
  g_dispatch[753].status = 1;
  g_dispatch[748].fn = HtsOpHitOrMiss;
  g_dispatch[748].status = 1;
  g_dispatch[758].fn = HtsOpMinkowskiAdd1;
  g_dispatch[758].status = 1;
  g_dispatch[756].fn = HtsOpMinkowskiSub1;
  g_dispatch[756].status = 1;
  g_dispatch[757].fn = HtsOpMinkowskiAdd2;
  g_dispatch[757].status = 1;
  g_dispatch[755].fn = HtsOpMinkowskiSub2;
  g_dispatch[755].status = 1;
  g_dispatch[1715].fn = HtsOpEllipticAxis;
  g_dispatch[1715].status = 1;
  g_dispatch[1702].fn = HtsOpMomentsRegion2nd;
  g_dispatch[1702].status = 1;
  g_dispatch[1701].fn = HtsOpMomentsRegion2ndInvar; g_dispatch[1701].status = 1;
  g_dispatch[1700].fn = HtsOpMomentsRegion2ndRelInvar; g_dispatch[1700].status = 1;
  g_dispatch[1691].fn = HtsOpMomentsRegion3rd; g_dispatch[1691].status = 1;
  g_dispatch[1690].fn = HtsOpMomentsRegion3rdInvar; g_dispatch[1690].status = 1;
  g_dispatch[1689].fn = HtsOpMomentsRegionCentral; g_dispatch[1689].status = 1;
  g_dispatch[1688].fn = HtsOpMomentsRegionCentralInvar; g_dispatch[1688].status = 1;
  g_dispatch[1712].fn = HtsOpEccentricity; g_dispatch[1712].status = 1;
  g_dispatch[1714].fn = HtsOpOrientationRegion; g_dispatch[1714].status = 1;
  g_dispatch[2113].fn = HtsOpHeightWidthRatio; g_dispatch[2113].status = 1;
  g_dispatch[1705].fn = HtsOpDiameterRegion; g_dispatch[1705].status = 1;
  g_dispatch[1723].fn = HtsOpCircularity; g_dispatch[1723].status = 1;
  g_dispatch[1719].fn = HtsOpContlength; g_dispatch[1719].status = 1;
  g_dispatch[1722].fn = HtsOpCompactness; g_dispatch[1722].status = 1;
  g_dispatch[1718].fn = HtsOpConvexity; g_dispatch[1718].status = 1;
  g_dispatch[1721].fn = HtsOpRectangularity; g_dispatch[1721].status = 1;
  g_dispatch[1694].fn = HtsOpSmallestCircle; g_dispatch[1694].status = 1;
  g_dispatch[1728].fn = HtsOpInnerRectangle1; g_dispatch[1728].status = 1;
  g_dispatch[1720].fn = HtsOpConnectAndHoles; g_dispatch[1720].status = 1;
  g_dispatch[1724].fn = HtsOpAreaHoles; g_dispatch[1724].status = 1;
  g_dispatch[1713].fn = HtsOpEulerNumber; g_dispatch[1713].status = 1;
  g_dispatch[1729].fn = HtsOpInnerCircle; g_dispatch[1729].status = 1;
  g_dispatch[1727].fn = HtsOpRoundness; g_dispatch[1727].status = 1;
  g_dispatch[1673].fn = HtsOpOrientationXld; g_dispatch[1673].status = 1;
  g_dispatch[1682].fn = HtsOpSmallestCircleXld; g_dispatch[1682].status = 1;
  g_dispatch[1668].fn = HtsOpAreaCenterPointsXld; g_dispatch[1668].status = 1;
  g_dispatch[1667].fn = HtsOpMomentsPointsXld; g_dispatch[1667].status = 1;
  g_dispatch[1665].fn = HtsOpEllipticAxisPointsXld; g_dispatch[1665].status = 1;
  g_dispatch[1666].fn = HtsOpOrientationPointsXld; g_dispatch[1666].status = 1;
  g_dispatch[1664].fn = HtsOpEccentricityPointsXld; g_dispatch[1664].status = 1;
  g_dispatch[1686].fn = HtsOpMomentsXld; g_dispatch[1686].status = 1;
  g_dispatch[1679].fn = HtsOpEllipticAxisXld; g_dispatch[1679].status = 1;
  g_dispatch[1674].fn = HtsOpEccentricityXld; g_dispatch[1674].status = 1;
  g_dispatch[2114].fn = HtsOpHeightWidthRatioXld; g_dispatch[2114].status = 1;
  g_dispatch[1675].fn = HtsOpCompactnessXld; g_dispatch[1675].status = 1;
  g_dispatch[1678].fn = HtsOpCircularityXld; g_dispatch[1678].status = 1;
  g_dispatch[1677].fn = HtsOpConvexityXld; g_dispatch[1677].status = 1;
  g_dispatch[2180].fn = HtsOpRectangularityXld; g_dispatch[2180].status = 1;
  g_dispatch[1676].fn = HtsOpDiameterXld; g_dispatch[1676].status = 1;
  g_dispatch[1680].fn = HtsOpSmallestRectangle2XldTuple; g_dispatch[1680].status = 1;
  g_dispatch[264].fn = HtsOpVectorAngleToRigid;
  g_dispatch[264].status = 1;
  g_dispatch[266].fn = HtsOpVectorToRigid;
  g_dispatch[266].status = 1;
  g_dispatch[940].fn = HtsOpCreateShapeModel;
  g_dispatch[940].status = 1;
  g_dispatch[932].fn = HtsOpFindShapeModel;
  g_dispatch[932].status = 1;
  /* hdevelop.exe has no T_create_shape_model / T_find_shape_model import at
     all: it routes both through the scaled operators, so those two ids have to
     answer as well or the HDevelop runtime never reaches the matcher. */
  g_dispatch[939].fn = HtsOpCreateScaledShapeModel;
  g_dispatch[939].status = 1;
  g_dispatch[931].fn = HtsOpFindScaledShapeModel;
  g_dispatch[931].status = 1;
  g_dispatch[921].fn = HtsOpClearShapeModel;
  g_dispatch[921].status = 1;
  g_dispatch[922].fn = HtsOpGetShapeModelContours;
  g_dispatch[922].status = 1;
  g_dispatch[244].fn = HtsOpHomMat3dTranspose;
  g_dispatch[244].status = 1;
  g_dispatch[243].fn = HtsOpHomMat3dDeterminant;
  g_dispatch[243].status = 1;
  g_dispatch[1743].fn = HtsOpGrayFeatures;
  g_dispatch[1743].status = 1;
  g_dispatch[1744].fn = HtsOpSelectGray;
  g_dispatch[1744].status = 1;
  g_dispatch[1745].fn = HtsOpMinMaxGray;
  g_dispatch[1745].status = 1;
  g_dispatch[1747].fn = HtsOpGrayHistoRange;
  g_dispatch[1747].status = 1;
  g_dispatch[1750].fn = HtsOpGrayHisto;
  g_dispatch[1750].status = 1;
  g_dispatch[1755].fn = HtsOpMomentsGrayPlane;
  g_dispatch[1755].status = 1;
  g_dispatch[1757].fn = HtsOpEllipticAxisGray;
  g_dispatch[1757].status = 1;
  g_dispatch[1758].fn = HtsOpAreaCenterGray;
  g_dispatch[1758].status = 1;
  g_dispatch[508].fn = HtsOpShapeTrans;
  g_dispatch[1693].fn = HtsOpSmallestRectangle1;
  g_dispatch[452].fn = HtsOpDynThreshold;
  g_dispatch[452].status = 1;
  g_dispatch[1147].fn = HtsOpFullDomain;
  g_dispatch[1147].status = 1;
  g_dispatch[1575].fn = HtsOpRgb1ToGray;
  g_dispatch[1575].status = 1;
  g_dispatch[1554].fn = HtsOpSobelAmp;
  g_dispatch[1554].status = 1;
  g_dispatch[1465].fn = HtsOpConvertImageType;
  g_dispatch[1465].status = 1;
  g_dispatch[1140].fn = HtsOpCropRectangle1;
  g_dispatch[1140].status = 1;
  g_dispatch[1141].fn = HtsOpCropPart;
  g_dispatch[1141].status = 1;
  g_dispatch[1621].fn = HtsOpRotateImage;
  g_dispatch[1621].status = 1;
  g_dispatch[491].fn = HtsOpMoveRegion;
  g_dispatch[491].status = 1;
  g_dispatch[499].fn = HtsOpClipRegion;
  g_dispatch[499].status = 1;
  g_dispatch[504].fn = HtsOpComplement;
  g_dispatch[504].status = 1;
  g_dispatch[600].fn = HtsOpGenRegionPoints;
  g_dispatch[600].status = 1;
  g_dispatch[616].fn = HtsOpGenRegionLine;
  g_dispatch[616].status = 1;
  g_dispatch[598].fn = HtsOpGenRegionPolygonFilled;
  g_dispatch[598].status = 1;
  g_dispatch[1692].fn = HtsOpSmallestRectangle2;
  g_dispatch[1692].status = 1;
  g_dispatch[1709].fn = HtsOpSelectShapeStd;
  g_dispatch[1709].status = 1;
  g_dispatch[1600].fn = HtsOpSubImage;
  g_dispatch[1604].fn = HtsOpAddImage;
  g_dispatch[1603].fn = HtsOpMultImage;
  g_dispatch[1602].fn = HtsOpDivImage;
  g_dispatch[1605].fn = HtsOpAbsImage;
  g_dispatch[1608].fn = HtsOpInvertImage;
  g_dispatch[578].fn  = HtsOpGenImageProto;
  g_dispatch[1412].fn = HtsOpMeanImage;
  g_dispatch[1544].fn = HtsOpEmphasize;            g_dispatch[1544].status = 1;
  g_dispatch[723].fn = HtsOpSortRegion;
  /* The five XLD operators the example corpus needs most:
     gen_cross_contour_xld (90 scripts) and gen_contour_polygon_xld (84),
     plus the three readers those scripts call next. */
  g_dispatch[15].fn = HtsOpGenCrossContourXld;
  g_dispatch[69].fn = HtsOpGetContourXld;
  g_dispatch[1680].fn = HtsOpSmallestRectangle2Xld; g_dispatch[1680].status = 1;
  g_dispatch[72].fn = HtsOpGenContourPolygonXld;
  g_dispatch[597].fn = HtsOpGenRegionContourXld;
  g_dispatch[1684].fn = HtsOpLengthXld;
  g_dispatch[482].fn = HtsOpUnion2;
  g_dispatch[483].fn = HtsOpUnion1;
  /* complement (504) is deliberately NOT registered: the shipped universe is
     512x512 in a script of its own but 830x512 after read_image of an 830 wide
     image, so the state that drives it is not known yet. Answering 9055 beats
     answering a silently wrong region. */
  g_dispatch[1133].fn = HtsOpCountChannels;
  g_dispatch[630].status = 1;
  g_dispatch[574].fn = HtsOpSetGrayval;
  g_dispatch[574].status = 1;

  /* P4.2 / P4.4 regions */
  g_dispatch[603].fn = HtsOpGenRectangle1;
  g_dispatch[603].status = 1;
  g_dispatch[501].fn = HtsOpConnection;
  g_dispatch[501].status = 1;
  g_dispatch[1725].fn = HtsOpAreaCenter; /* area_center */
  g_dispatch[1725].status = 1;
  g_dispatch[601].fn = HtsOpGenRegionRuns; /* gen_region_runs */
  g_dispatch[601].status = 1;
  g_dispatch[1697].fn = HtsOpSelectShape;
  g_dispatch[1697].status = 1;

  /* P4.4 geometry */
  g_dispatch[1370].fn = HtsOpDistancePp;
  g_dispatch[1370].status = 1;
  g_dispatch[1364].fn = HtsOpAngleLx;
  g_dispatch[1364].status = 1;

  /* P4.5 homogeneous matrices */
  g_dispatch[288].fn = HtsOpHomMat2dIdentity;
  g_dispatch[288].status = 1;
  g_dispatch[287].fn = HtsOpHomMat2dTranslate;
  g_dispatch[287].status = 1;
  g_dispatch[283].fn = HtsOpHomMat2dRotate;
  g_dispatch[283].status = 1;
  g_dispatch[273].fn = HtsOpAffineTransPoint2d;
  g_dispatch[273].status = 1;
  g_dispatch[286].fn = HtsOpHomMat2dTranslateLocal;
  g_dispatch[286].status = 1;
  g_dispatch[282].fn = HtsOpHomMat2dRotateLocal;
  g_dispatch[282].status = 1;
  g_dispatch[285].fn = HtsOpHomMat2dScale;
  g_dispatch[285].status = 1;
  g_dispatch[284].fn = HtsOpHomMat2dScaleLocal;
  g_dispatch[284].status = 1;
  g_dispatch[277].fn = HtsOpHomMat2dCompose;
  g_dispatch[277].status = 1;
  g_dispatch[276].fn = HtsOpHomMat2dInvert;
  g_dispatch[276].status = 1;
  g_dispatch[275].fn = HtsOpHomMat2dTranspose;
  g_dispatch[275].status = 1;
  g_dispatch[274].fn = HtsOpHomMat2dDeterminant;
  g_dispatch[274].status = 1;

  /* 3D poses (source/hlib/mathematics/pose.c) */
  g_dispatch[1915].fn = HtsOpCreatePose;
  g_dispatch[1915].status = 1;
  g_dispatch[1929].fn = HtsOpPoseToHomMat3D;
  g_dispatch[1929].status = 1;
  g_dispatch[227].fn = HtsOpPoseInvert;
  g_dispatch[227].status = 1;
  g_dispatch[241].fn = HtsOpAffineTransPoint3D;
  g_dispatch[241].status = 1;
  g_dispatch[253].fn = HtsOpHomMat3dIdentity;
  g_dispatch[253].status = 1;
  g_dispatch[252].fn = HtsOpHomMat3dTranslate;
  g_dispatch[252].status = 1;
  g_dispatch[251].fn = HtsOpHomMat3dTranslateLocal;
  g_dispatch[251].status = 1;
  g_dispatch[248].fn = HtsOpHomMat3dRotate;
  g_dispatch[248].status = 1;
  g_dispatch[247].fn = HtsOpHomMat3dRotateLocal;
  g_dispatch[247].status = 1;
  g_dispatch[249].fn = HtsOpHomMat3dScaleLocal;
  g_dispatch[249].status = 1;
  g_dispatch[245].fn = HtsOpHomMat3dInvert;
  g_dispatch[245].status = 1;
  g_dispatch[246].fn = HtsOpHomMat3dCompose;
  g_dispatch[246].status = 1;
  g_dispatch[1928].fn = HtsOpHomMat3dToPose;
  g_dispatch[1928].status = 1;
  g_dispatch[228].fn = HtsOpPoseCompose;
  g_dispatch[228].status = 1;
  g_dispatch[1925].fn = HtsOpProjectPointHomMat3d;
  g_dispatch[1925].status = 1;
  g_dispatch[1924].fn = HtsOpProjectHomPointHomMat3d;
  g_dispatch[1924].status = 1;
  g_dispatch[229].fn = HtsOpQuatToHomMat3d;
  g_dispatch[229].status = 1;
  g_dispatch[232].fn = HtsOpQuatCompose;
  g_dispatch[232].status = 1;
  g_dispatch[2074].fn = HtsOpPoseToDualQuat;
  g_dispatch[2074].status = 1;
  g_dispatch[2058].fn = HtsOpDualQuatToPose;
  g_dispatch[2058].status = 1;
  g_dispatch[2053].fn = HtsOpDualQuatCompose;
  g_dispatch[2053].status = 1;
  g_dispatch[272].fn = HtsOpAffineTransPixel;
  g_dispatch[272].status = 1;
  g_dispatch[263].fn = HtsOpHomMat2dToAffinePar;
  g_dispatch[263].status = 1;

  /* image resampling (source/hlib/image/zoom.c) */
  g_dispatch[1618].fn = HtsOpZoomImageFactor;
  g_dispatch[1618].status = 1;
  g_dispatch[1619].fn = HtsOpZoomImageSize;
  g_dispatch[1619].status = 1;

  /* projective transforms (source/hlib/mathematics/projective.c) */
  g_dispatch[270].fn = HtsOpProjectiveTransPixel;
  g_dispatch[270].status = 1;
  g_dispatch[271].fn = HtsOpProjectiveTransPoint2d;
  g_dispatch[271].status = 1;
  g_dispatch[1615].fn = HtsOpProjectiveTransImage;
  g_dispatch[1615].status = 1;
  g_dispatch[1614].fn = HtsOpProjectiveTransImageSize;
  g_dispatch[1614].status = 1;
  g_dispatch[1617].fn = HtsOpAffineTransImage;
  g_dispatch[1617].status = 1;
  g_dispatch[1616].fn = HtsOpAffineTransImageSize;
  g_dispatch[1616].status = 1;

  /* graphics: display primitives (source/hlib/graphics/window.c) */
  g_dispatch[2064].fn = HtsOpFlushBuffer;
  g_dispatch[2064].status = 1;

  /* camera model (source/hlib/mathematics/pose.c) */
  g_dispatch[1927].fn = HtsOpCamParPoseToHomMat3d;
  g_dispatch[1927].status = 1;

  /* XLD transformations (source/hlib/xld/xld.c) */
  g_dispatch[49].fn = HtsOpAffineTransContourXld;
  g_dispatch[24].fn = HtsOpGenRectangle2ContourXld;
  g_dispatch[24].status = 1;
  g_dispatch[50].fn = HtsOpCloseContoursXld;
  g_dispatch[50].status = 1;
  g_dispatch[14].fn = HtsOpCropContoursXld;
  g_dispatch[14].status = 1;
  g_dispatch[70].fn = HtsOpGenContourRegionXld;
  g_dispatch[70].status = 1;
  g_dispatch[1687].fn = HtsOpAreaCenterXld;
  g_dispatch[1687].status = 1;
  g_dispatch[49].status = 1;

  /* camera parameter conversions (source/hlib/mathematics/campar.c) */
  g_dispatch[1899].fn = HtsOpCamParToCamMat;
  g_dispatch[1899].status = 1;
  g_dispatch[1900].fn = HtsOpCamMatToCamPar;
  g_dispatch[1900].status = 1;

  /* object handles (source/hlib/base/objops.c) */
  g_dispatch[592].fn = HtsOpCountObj;    /* count_obj     */
  g_dispatch[592].status = 1;
  g_dispatch[617].fn = HtsOpGenEmptyObj; /* gen_empty_obj */
  g_dispatch[617].status = 1;
  g_dispatch[584].fn = HtsOpConcatObj;   /* concat_obj    */
  g_dispatch[584].status = 1;
  g_dispatch[583].fn = HtsOpCopyObj;     /* copy_obj      */
  g_dispatch[583].status = 1;
  g_dispatch[586].fn = HtsOpCopyImage;   /* copy_image    */
  g_dispatch[586].status = 1;
  g_dispatch[585].fn = HtsOpClearObj;    /* clear_obj     */
  g_dispatch[1182].fn = HtsOpGetWindowPointer3; /* get_window_pointer3 */
  g_dispatch[1182].status = 1;
  g_dispatch[1706].fn = HtsOpTestRegionPoint; /* test_region_point */
  g_dispatch[1706].status = 1;
  g_dispatch[1135].fn = HtsOpAccessChannel;   /* access_channel   */
  g_dispatch[1135].status = 1;
  g_dispatch[1681].fn = HtsOpSmallestRectangle1Xld; /* smallest_rectangle1_xld */
  g_dispatch[1681].status = 1;
  g_dispatch[582].fn = HtsOpObjToInteger; /* obj_to_integer */
  g_dispatch[582].status = 1;
  g_dispatch[594].fn = HtsOpGetObjClass; /* get_obj_class */
  g_dispatch[594].status = 1;
  g_dispatch[585].status = 1;
  /* graphics: window state layer.  None of these rasterise; see
     hlib/graphics/window.h for the measured -1 size and parameter rules. */
  g_dispatch[1173].fn = HtsOpSetWindowType;       g_dispatch[1173].status = 1;
  g_dispatch[1175].fn = HtsOpGetWindowAttr;       g_dispatch[1175].status = 1;
  g_dispatch[1176].fn = HtsOpSetWindowAttr;       g_dispatch[1176].status = 1;
  g_dispatch[1252].fn = HtsOpQueryShape;          g_dispatch[1252].status = 1;
  g_dispatch[1286].fn = HtsOpQueryLut;            g_dispatch[1286].status = 1;
  g_dispatch[1259].fn = HtsOpQueryColor;          g_dispatch[1259].status = 1;
  g_dispatch[1240].fn = HtsOpGetRgb;              g_dispatch[1240].status = 1;
  g_dispatch[1224].fn = HtsOpSetRgb;              g_dispatch[1224].status = 1;
  g_dispatch[318].fn  = HtsOpSetCheck;            g_dispatch[318].status  = 1;
  g_dispatch[2285].fn = HtsOpTupleConstant;       g_dispatch[2285].status = 1;
  g_dispatch[1178].fn = HtsOpOpenWindow;          g_dispatch[1178].status = 1;
  g_dispatch[1187].fn = HtsOpCloseWindow;         g_dispatch[1187].status = 1;
  g_dispatch[1188].fn = HtsOpClearWindow;         g_dispatch[1188].status = 1;
  g_dispatch[625].fn = HtsOpGetImagePointer1;      g_dispatch[625].status = 1;
  g_dispatch[624].fn = HtsOpGetImagePointer3;
  g_dispatch[624].status = 1;
  g_dispatch[1183].fn = HtsOpGetWindowExtents;    g_dispatch[1183].status = 1;
  g_dispatch[1174].fn = HtsOpSetWindowExtents;    g_dispatch[1174].status = 1;
  g_dispatch[1227].fn = HtsOpSetPart;             g_dispatch[1227].status = 1;
  g_dispatch[1243].fn = HtsOpGetPart;             g_dispatch[1243].status = 1;
  g_dispatch[2043].fn = HtsOpConvertCoordinatesImageToWindow;
  g_dispatch[2043].status = 1;
  g_dispatch[2044].fn = HtsOpConvertCoordinatesWindowToImage;
  g_dispatch[2044].status = 1;
  g_dispatch[1197].fn = HtsOpGetTposition;      g_dispatch[1197].status = 1;
  g_dispatch[1281].fn = HtsOpGetMposition;      g_dispatch[1281].status = 1;
  g_dispatch[1283].fn = HtsOpGetMbutton;        g_dispatch[1283].status = 1;
  g_dispatch[2082].fn = HtsOpSendMouseDoubleClickEvent;
  g_dispatch[2082].status = 1;
  g_dispatch[2083].fn = HtsOpSendMouseDownEvent;
  g_dispatch[2083].status = 1;
  g_dispatch[2084].fn = HtsOpSendMouseDragEvent;
  g_dispatch[2084].status = 1;
  g_dispatch[2085].fn = HtsOpSendMouseUpEvent;
  g_dispatch[2085].status = 1;
  g_dispatch[1321].fn = HtsOpDrawRectangle1;    g_dispatch[1321].status = 1;
  g_dispatch[1325].fn = HtsOpDrawLine;          g_dispatch[1325].status = 1;
  g_dispatch[1323].fn = HtsOpDrawPoint;         g_dispatch[1323].status = 1;
  g_dispatch[1238].fn = HtsOpSetColor;            g_dispatch[1238].status = 1;
  g_dispatch[1239].fn = HtsOpGetShape;           g_dispatch[1239].status = 1;
  g_dispatch[1244].fn = HtsOpGetPaint;           g_dispatch[1244].status = 1;
  g_dispatch[1245].fn = HtsOpGetLineWidth;       g_dispatch[1245].status = 1;
  g_dispatch[1246].fn = HtsOpGetLineStyle;       g_dispatch[1246].status = 1;
  g_dispatch[1247].fn = HtsOpGetLineApprox;      g_dispatch[1247].status = 1;
  g_dispatch[1250].fn = HtsOpGetDraw;            g_dispatch[1250].status = 1;
  g_dispatch[1289].fn = HtsOpGetLut;             g_dispatch[1289].status = 1;
  g_dispatch[2171].fn = HtsOpGetContourStyle;    g_dispatch[2171].status = 1;
  g_dispatch[1237].fn = HtsOpSetColored;          g_dispatch[1237].status = 1;
  g_dispatch[1235].fn = HtsOpSetDraw;             g_dispatch[1235].status = 1;
  g_dispatch[1229].fn = HtsOpSetLineWidth;        g_dispatch[1229].status = 1;
  g_dispatch[1230].fn = HtsOpSetLineStyle;        g_dispatch[1230].status = 1;
  g_dispatch[1231].fn = HtsOpSetLineApprox;       g_dispatch[1231].status = 1;
  g_dispatch[1228].fn = HtsOpSetPaint;            g_dispatch[1228].status = 1;
  g_dispatch[1223].fn = HtsOpSetShape;            g_dispatch[1223].status = 1;
  g_dispatch[1290].fn = HtsOpSetLut;              g_dispatch[1290].status = 1;
  g_dispatch[2173].fn = HtsOpSetContourStyle;     g_dispatch[2173].status = 1;
  g_dispatch[1221].fn = HtsOpGetWindowParam;      g_dispatch[1221].status = 1;
  g_dispatch[1222].fn = HtsOpSetWindowParam;      g_dispatch[1222].status = 1;
  g_dispatch[2089].fn = HtsOpSetContentUpdateCallback; g_dispatch[2089].status = 1;
  g_dispatch[1177].fn = HtsOpQueryWindowType;     g_dispatch[1177].status = 1;
  g_dispatch[1181].fn = HtsOpGetWindowType;       g_dispatch[1181].status = 1;
  g_dispatch[1200].fn = HtsOpQueryFont;           g_dispatch[1200].status = 1;
  g_dispatch[1202].fn = HtsOpSetFont;             g_dispatch[1202].status = 1;
  g_dispatch[1203].fn = HtsOpGetFont;             g_dispatch[1203].status = 1;
  g_dispatch[1198].fn = HtsOpGetFontExtents;      g_dispatch[1198].status = 1;
  g_dispatch[1199].fn = HtsOpGetStringExtents;    g_dispatch[1199].status = 1;
  g_dispatch[1192].fn = HtsOpSetTposition;        g_dispatch[1192].status = 1;
  g_dispatch[1190].fn = HtsOpWriteString;         g_dispatch[1190].status = 1;

  /* drawing: region and image land in the per-window raster; dump_window_image
     hands that raster back as an image so tests can compare pixels */
  g_dispatch[1276].fn = HtsOpDispObj;             g_dispatch[1276].status = 1;
  g_dispatch[1266].fn = HtsOpDispLine;             g_dispatch[1266].status = 1;
  g_dispatch[1267].fn = HtsOpDispCross;            g_dispatch[1267].status = 1;
  g_dispatch[1273].fn = HtsOpDispCircle;           g_dispatch[1273].status = 1;
  g_dispatch[1274].fn = HtsOpDispArrow;            g_dispatch[1274].status = 1;
  g_dispatch[1264].fn = HtsOpDispRectangle1;       g_dispatch[1264].status = 1;
  g_dispatch[1262].fn = HtsOpDispRegion;          g_dispatch[1262].status = 1;
  g_dispatch[1268].fn = HtsOpDispImage;           g_dispatch[1268].status = 1;
  g_dispatch[74].fn   = HtsOpDispXld;             g_dispatch[74].status   = 1;
  g_dispatch[2049].fn = HtsOpDispText;            g_dispatch[2049].status = 1;
  g_dispatch[1184].fn = HtsOpDumpWindowImage;     g_dispatch[1184].status = 1;

  g_registered = true;
}

/* Temporary diagnostic: a host that only reports the numeric error gives no way
   back to the operator, so every rejected id can be appended to a file. Set
   HTS_MISSOP_LOG to a path to enable it; without the variable nothing happens. */
static void HtsLogUnavailableOp(int opid)
{
  char const* path = getenv("HTS_MISSOP_LOG");
  char const* name;
  FILE*       f;

  if (path == NULL || *path == '\0')
    return;
  name = HOpName(opid);
  f = fopen(path, "a");
  if (f == NULL)
    return;
  fprintf(f, "%d %s\n", opid, name != NULL ? name : "?");
  fclose(f);
}

/* Diagnostic: one line per CCallHProc entry and per early return, so a host that
   reports only a numeric failure can still be traced to the check that stopped
   it. HTS_CCALL_LOG names the file; without it nothing is written. */
static void HtsLogCCall(char const* what, int opid, Herror rc)
{
  static int enabled = -1;
  static char const* lp;
  FILE*       f;

  if (enabled < 0)
  {
    lp = getenv("HTS_CCALL_LOG");
    enabled = lp != NULL && lp[0] != 0;
  }
  if (!enabled)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  fprintf(f, "%llu %s opid=%d rc=%d\n",
          (unsigned long long)__rdtsc() / 1000000ull, what, opid, (int)rc);
  fclose(f);
}

/* Diagnostic: append "<opid> <name> <code>" for one failing operator body. Set
   HTS_OPFAIL_LOG to a path to enable it. */
static void HtsLogFailedOp(int opid, Herror rc)
{
  char const* path = getenv("HTS_OPFAIL_LOG");
  char const* name;
  FILE*       f;

  if (path == NULL || *path == '\0')
    return;
  name = HOpName(opid);
  f = fopen(path, "a");
  if (f == NULL)
    return;
  fprintf(f, "%d %s %d\n", opid, name != NULL ? name : "?", (int)rc);
  fclose(f);
}

/* CCallHProc @0x180750c40 -------------------------------------------------- */

static void HtsLogTargetState(Hproc_handle proc, int opid, char const* phase)
{
  static int enabled = -1;
  static char const* lp;
  int         wanted = (opid == 1178 || opid == 1637 || opid == 110 ||
                        opid == 134 || opid == 142 || opid == 1652 || opid == 1146);
  FILE*       f;
  int         i;

  if (!wanted)
    return;
  if (enabled < 0)
  {
    lp = getenv("HTS_TARGET_STATE");
    enabled = lp != NULL && lp[0] != 0;
  }
  if (!enabled)
    return;
  f = fopen(lp, "a");
  if (f == NULL)
    return;
  fprintf(f, "%s opid=%d", phase, opid);
  if (opid == 1637)
    fprintf(f, " options=%p", (void*)HtsInCtrl(proc, 1));
  for (i = 0; i < 3; i++)
  {
    HProcParam* in = HtsInCtrl(proc, i);
    HProcParam* out = HtsOutCtrl(proc, i);

    fprintf(f, " i%d=(t%d,n%d,c%d)", i,
            in != NULL ? in->type : -1, in != NULL ? (int)in->num : -1,
            in != NULL ? (int)in->capacity : -1);
    fprintf(f, " o%d=(t%d,n%d,c%d)", i,
            out != NULL ? out->type : -1, out != NULL ? (int)out->num : -1,
            out != NULL ? (int)out->capacity : -1);
  }
  fputc('\n', f);
  fclose(f);
}

HLibExport Herror CCallHProc(Hproc_handle proc)
{
  HProcInstance* p;
  HOpEntry*      entry;
  int            opid;

  if (proc == NULL)
  {
    HtsLogCCall("null-proc", -1, H_MSG_FAIL);
    return H_MSG_FAIL;
  }

  HtsRegisterOperators();
  p    = (HProcInstance*)proc;
  opid = (int)p->creator;
  HtsLogCCall("enter", opid, H_MSG_OK);
  {
    static int enabled = -1;
    static char const* lp;

    if (enabled < 0)
    {
      lp = getenv("HTS_CALLER_LOG");
      enabled = lp != NULL && lp[0] != 0;
    }
    if (enabled)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        fprintf(f, "opid=%d caller=%p\n", opid, _ReturnAddress());
        fclose(f);
      }
    }
  }
  if (opid < 0 || opid >= HERRLITE_OP_COUNT || !HOpIdIsValid(opid))
  {
    HtsLogCCall("bad-opid", opid, HERRLITE_OP_UNAVAILABLE);
    return HERRLITE_OP_UNAVAILABLE;
  }

  entry = &g_dispatch[opid];
  if (entry->status == -1)
    return H_MSG_OK;
  if (entry->fn == NULL)
  {
    HtsLogCCall("no-body", opid, HERRLITE_OP_UNAVAILABLE);
    HtsLogUnavailableOp(opid);
    return HERRLITE_OP_UNAVAILABLE;
  }

  /* The shipped runtime answers 4051 as soon as a body touches an input object
     whose handle was cleared, and the code comes from the object database
     rather than from the body. Checking here gives every operator that
     behaviour at once -- measured: count_obj, area_center, select_shape and
     connection all report "Image data management: object has been deleted
     already" after clear_obj, while an empty gen_empty_obj object still
     counts 0. */
  {
    int par;
    int nobj = HOIGet_NumInpObjPar(opid);

    if (nobj > HPROC_MAX_OBJ_PAR)
      nobj = HPROC_MAX_OBJ_PAR;
    for (par = 1; par <= nobj; par++)
    {
      Herror obj_err = HProcInObjValidate(proc, par);

      if (obj_err != H_MSG_OK)
      {
        HtsLogCCall("obj-invalid", opid, obj_err);
        return obj_err;
      }
    }
  }

  /* The shipped body returns its Herror in EAX and this function hands it back
     unchanged (0x180750c40 keeps the body result across the bookkeeping and
     returns it). HalconLite bodies are `void`, so they report a failure through
     HProcFail and the slot is cleared here for the success case. */
  HProcFail(proc, H_MSG_OK);
  {
    static int enabled = -1;
    static char const* lp;

    if (enabled < 0)
    {
      lp = getenv("HTS_OPCALL_LOG");
      enabled = lp != NULL && lp[0] != 0;
    }
    if (enabled)
    {
      FILE* f = fopen(lp, "a");

      if (f != NULL)
      {
        char const* nm = HOpName(opid);

        fprintf(f, "call %d %s\n", opid, nm != NULL ? nm : "?");
        fclose(f);
      }
    }
  }
  HtsLogTargetState(proc, opid, "pre");
  HtsOpTimeInvoke(proc, opid, entry->fn);
  HtsLogTargetState(proc, opid, "post");
  {
    Herror rc = HProcResult(proc);

    /* HTS_OPFAIL_LOG records every operator that answered something other than
       success, which is how a host's failing start-up sequence is located
       without a debugger. Without the variable nothing is written. */
    if (rc != H_MSG_OK)
      HtsLogFailedOp(opid, rc);
    return rc;
  }
}

/* HTS_OP_TIME=<file>: per-operator wall-clock profile.  Time around the body
   invocation is accumulated per opid with QueryPerformanceCounter and a
   summary sorted by total time is written at process exit.  Nested operator
   calls (an operator body invoking another operator) count in both entries,
   so read the list top-down.  Without the variable the wrapper is a plain
   pass-through. */
static double  g_op_time_ms[HERRLITE_OP_COUNT];
static INT4_8  g_op_time_count[HERRLITE_OP_COUNT];
static int     g_op_time_enabled = -1;
static char    g_op_time_path[1024];

static void HtsOpTimeDump(void)
{
  int   order[HERRLITE_OP_COUNT];
  int   n = 0;
  int   i;
  FILE* f;

  for (i = 0; i < HERRLITE_OP_COUNT; i++)
    if (g_op_time_count[i] > 0)
      order[n++] = i;
  /* insertion sort by total time, descending: n stays small in practice */
  for (i = 1; i < n; i++)
  {
    int   key = order[i];
    int   j   = i - 1;

    while (j >= 0 && g_op_time_ms[order[j]] < g_op_time_ms[key])
    {
      order[j + 1] = order[j];
      j--;
    }
    order[j + 1] = key;
  }
  f = fopen(g_op_time_path, "w");
  if (f == NULL)
    return;
  fprintf(f, "opid  count  total_ms  name\n");
  for (i = 0; i < n; i++)
  {
    int const   oid = order[i];
    char const* nm  = HOpName(oid);

    fprintf(f, "%d  %lld  %.3f  %s\n", oid, (long long)g_op_time_count[oid],
            g_op_time_ms[oid], nm != NULL ? nm : "?");
  }
  fclose(f);
}

static void HtsOpTimeInvoke(Hproc_handle proc, int opid,
                            void (*fn)(Hproc_handle))
{
  if (g_op_time_enabled < 0)
  {
    char const* lp = getenv("HTS_OP_TIME");

    g_op_time_enabled = lp != NULL && lp[0] != 0;
    if (g_op_time_enabled)
    {
      snprintf(g_op_time_path, sizeof g_op_time_path, "%s", lp);
      atexit(HtsOpTimeDump);
    }
  }
  if (!g_op_time_enabled)
  {
    HtsWindowThreadInvoke(proc, opid, fn);
    return;
  }
  {
    LARGE_INTEGER t0;
    LARGE_INTEGER t1;
    LARGE_INTEGER freq;

    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    HtsWindowThreadInvoke(proc, opid, fn);
    QueryPerformanceCounter(&t1);
    if (opid >= 0 && opid < HERRLITE_OP_COUNT)
    {
      g_op_time_ms[opid] +=
          (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
      g_op_time_count[opid]++;
    }
  }
}

/* set_check( : : Check : )
 *
 * A process-wide diagnostic switch of the shipped runtime (Check is a name such
 * as 'father' or '~father').  hdevelop toggles it while starting up; this tree
 * has no comparable internal checks, so the call only has to succeed. */
void HtsOpSetCheck(Hproc_handle proc_handle)
{
  static int         initialized;
  static char const* lp;

  if (!initialized)
  {
    lp = getenv("HTS_CHECK_LOG");
    initialized = 1;
  }
  if (lp != NULL && lp[0] != 0)
  {
    HProcParam* in = HtsInCtrl(proc_handle, 0);
    char        txt[128];
    FILE*       f;

    txt[0] = 0;
    if (in != NULL)
    {
      char const* s = HtsElemString(in, 0);

      snprintf(txt, sizeof txt, "%s", s != NULL ? s : "");
    }
    f = fopen(lp, "a");
    if (f != NULL)
    {
      fprintf(f, "set_check [%s] num=%lld\n", txt,
              in != NULL ? (long long)in->num : -1LL);
      fclose(f);
    }
  }
}

/* Crash-proofing sweep: every operator present in the signature table but
 * without a litecore body answers 5056 (not implemented) instead of
 * jumping a null dispatch entry.  These registrations are replaced one by
 * one as operators are measured and implemented. */
void HtsOpNotImplemented(Hproc_handle proc_handle)
{
  HProcFail(proc_handle, 5056);
}
