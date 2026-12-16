# 符号归属清单

由 `tools/classify_symbols.py` 生成，数据源为发行版 `bin/` 下的原生 PE。
仅用于规划，不构成行为证明。

- `halcon.dll`       3353 个导出
- `halconc.dll`      4135 个导出
- `halconcpp.dll`    14098 个导出
- `hdevenginecpp.dll` 1065 个导出

---

### halcon.dll

| 类别 | 数量 |
|---|---:|
| `其他 plain C` | 1623 |
| `算子实现 (H*)` | 1438 |
| `运行时设施 (H*)` | 204 |
| `C 调用框架 (Hc*)` | 47 |
| `紧凑 I/O (CLI*)` | 20 |
| `内部/修饰名` | 12 |
| `块分配器` | 9 |
| **合计** | **3353** |

### halconc.dll

| 类别 | 数量 |
|---|---:|
| `泛型算子 (T_)` | 2316 |
| `算子 (类型安全)` | 1751 |
| `元组底层 (F_)` | 42 |
| `C 调用框架 (Hc)` | 24 |
| `内存/类型辅助` | 2 |
| **合计** | **4135** |

### halconcpp.dll（按所属类，取前 40）

| 类别 | 数量 |
|---|---:|
| `HalconCpp` | 6653 |
| `HImage` | 1153 |
| `(自由函数)` | 626 |
| `HRegion` | 484 |
| `HTuple` | 285 |
| `HXLDCont` | 253 |
| `HWindow` | 247 |
| `HObjectModel3D` | 202 |
| `HCamPar` | 151 |
| `HMisc` | 150 |
| `HHomMat2D` | 140 |
| `HPose` | 132 |
| `HDlLayer` | 127 |
| `HMatrix` | 116 |
| `HMetrologyModel` | 92 |
| `HXLD` | 90 |
| `HShapeModel` | 85 |
| `HSystem` | 76 |
| `HOCRMlp` | 64 |
| `HXLDPoly` | 62 |
| `HClassMlp` | 59 |
| `HDeformableModel` | 58 |
| `HDlModel` | 57 |
| `HMeasure` | 54 |
| `HClassSvm` | 51 |
| `HBarCode` | 51 |
| `HOCRSvm` | 51 |
| `HalconAPI` | 50 |
| `HDict` | 50 |
| `HFunction1D` | 49 |
| `HScene3D` | 47 |
| `HCalibData` | 46 |
| `HClassGmm` | 45 |
| `HSocket` | 45 |
| `HTemplate` | 43 |
| `HClassTrainData` | 43 |
| `HHomMat3D` | 43 |
| `HSurfaceModel` | 42 |
| `HSampleIdentifier` | 41 |
| `HDescriptorModel` | 39 |
| `HDataCode2D` | 38 |
| `HInfo` | 38 |
| `HComponentTraining` | 37 |
| `HDrawingObject` | 37 |
| `HMessage` | 36 |
| `HOCRKnn` | 36 |
| `HSheetOfLightModel` | 35 |
| `HObject` | 34 |
| `HXLDPara` | 33 |
| `HComponentModel` | 33 |
| `HIODevice` | 33 |
| `HOCRBox` | 33 |
| `HXLDModPara` | 32 |
| `HNCCModel` | 32 |
| `HXLDExtPara` | 31 |
| `HDeformableSurfaceModel` | 30 |
| `HClassBox` | 30 |
| `HStructuredLightModel` | 30 |
| `HClassKnn` | 29 |
| `HTextureInspectionModel` | 29 |
| `HFramegrabber` | 29 |
| `HShapeModel3D` | 29 |
| `HDualQuaternion` | 29 |
| `HCameraSetupModel` | 28 |
| `HStereoModel` | 27 |
| `HVariationModel` | 26 |
| `HXLDDistTrans` | 25 |
| `HOCV` | 23 |
| `HSurfaceMatchingResult` | 23 |
| `HOCRCnn` | 22 |
| `HDevThread` | 22 |
| `HDlModelCounting` | 21 |
| `HDlModelOcr` | 21 |
| `HDlClassifier` | 21 |
| `HIOChannel` | 21 |
| `HComputeDevice` | 19 |
| `HTupleElement` | 19 |
| `HMessageQueue` | 18 |
| `HFile` | 17 |
| `VHTupleElementData` | 16 |
| `HDeepMatching3D` | 16 |
| `HSerial` | 16 |
| `HTextModel` | 16 |
| `HException` | 16 |
| `HBeadInspectionModel` | 15 |
| `HLexicon` | 15 |
| `HQuaternion` | 14 |
| `HDeformableSurfaceMatchingResult` | 13 |
| `HHandleBase` | 13 |
| `HSerializedItem` | 13 |
| `HString` | 13 |
| `HDlPrune` | 12 |
| `HVector` | 12 |
| `HBgEsti` | 12 |
| `HDlDevice` | 12 |
| `HTextResult` | 12 |
| `HTextureInspectionResult` | 11 |
| `HTupleVector` | 11 |
| `HObjectBase` | 10 |
| `HCondition` | 10 |
| `HObjectVector` | 10 |
| `HEvent` | 9 |
| `HFeatureSet` | 9 |
| `HGenericShapeModelResult` | 9 |
| `HMutex` | 9 |
| `HClassLUT` | 8 |
| `HDlClassifierTrainResult` | 8 |
| `HHandle` | 8 |
| `HScatteredDataInterpolator` | 8 |
| `HBarrier` | 7 |
| `HDlClassifierResult` | 7 |
| `HMemoryBlock` | 7 |
| `HColorTransLUT` | 6 |
| `HDataArray` | 6 |
| `HDevWindowStack` | 6 |
| `HOperatorException` | 6 |
| `HBarCodeArray` | 5 |
| `HBarrierArray` | 5 |
| `HBeadInspectionModelArray` | 5 |
| `HBgEstiArray` | 5 |
| `HCalibDataArray` | 5 |
| `HCameraSetupModelArray` | 5 |
| `HClassBoxArray` | 5 |
| `HClassGmmArray` | 5 |
| `HClassKnnArray` | 5 |
| `HClassLUTArray` | 5 |
| `HClassMlpArray` | 5 |
| `HClassSvmArray` | 5 |
| `HClassTrainDataArray` | 5 |
| `HColorTransLUTArray` | 5 |
| `HComponentModelArray` | 5 |
| `HComponentTrainingArray` | 5 |
| `HComputeDeviceArray` | 5 |
| `HConditionArray` | 5 |
| `HDataCode2DArray` | 5 |
| `HDeepMatching3DArray` | 5 |
| `HDeformableModelArray` | 5 |
| `HDeformableSurfaceMatchingResultArray` | 5 |
| `HDeformableSurfaceModelArray` | 5 |
| `HDescriptorModelArray` | 5 |
| `HDictArray` | 5 |
| `HDlClassifierArray` | 5 |
| `HDlClassifierResultArray` | 5 |
| `HDlClassifierTrainResultArray` | 5 |
| `HDlDeviceArray` | 5 |
| `HDlLayerArray` | 5 |
| `HDlModelArray` | 5 |
| `HDlModelCountingArray` | 5 |
| `HDlModelOcrArray` | 5 |
| `HDlPruneArray` | 5 |
| `HDrawingObjectArray` | 5 |
| `HEncryptedItemArray` | 5 |
| `HEventArray` | 5 |
| `HFeatureSetArray` | 5 |
| `HFileArray` | 5 |
| `HFramegrabberArray` | 5 |
| `HGenericShapeModelResultArray` | 5 |
| `HHandleArray` | 5 |
| `HIOChannelArray` | 5 |
| `HIODeviceArray` | 5 |
| `HLexiconArray` | 5 |
| `HMatrixArray` | 5 |
| `HMeasureArray` | 5 |
| `HMemoryBlockArray` | 5 |
| `HMessageArray` | 5 |
| `HMessageQueueArray` | 5 |
| `HMetrologyModelArray` | 5 |
| `HMutexArray` | 5 |
| `HNCCModelArray` | 5 |
| `HOCRBoxArray` | 5 |
| `HOCRCnnArray` | 5 |
| `HOCRKnnArray` | 5 |
| `HOCRMlpArray` | 5 |
| `HOCRSvmArray` | 5 |
| `HOCVArray` | 5 |
| `HObjectModel3DArray` | 5 |
| `HSampleIdentifierArray` | 5 |
| `HScatteredDataInterpolatorArray` | 5 |
| `HScene3DArray` | 5 |
| `HSerialArray` | 5 |
| `HSerializedItemArray` | 5 |
| `HShapeModel3DArray` | 5 |
| `HShapeModelArray` | 5 |
| `HSheetOfLightModelArray` | 5 |
| `HSocketArray` | 5 |
| `HStereoModelArray` | 5 |
| `HStructuredLightModelArray` | 5 |
| `HSurfaceMatchingResultArray` | 5 |
| `HSurfaceModelArray` | 5 |
| `HTemplateArray` | 5 |
| `HTextModelArray` | 5 |
| `HTextResultArray` | 5 |
| `HTextureInspectionModelArray` | 5 |
| `HTextureInspectionResultArray` | 5 |
| `HVariationModelArray` | 5 |
| `HWindowArray` | 5 |
| `HXLDDistTransArray` | 5 |
| `HSmartPtr` | 5 |
| `HEncryptedItem` | 4 |
| `HTupleAccessException` | 4 |
| `HVectorAccessException` | 4 |
| `HDataBase` | 3 |
| `HSmartPtrRef` | 3 |
| `HDualQuaternionArray` | 2 |
| `HHomMat2DArray` | 2 |
| `HHomMat3DArray` | 2 |
| `HPoseArray` | 2 |
| `HQuaternionArray` | 2 |
| `HDevThreadContext` | 1 |
| **合计** | **14098** |

### hdevenginecpp.dll

| 类别 | 数量 |
|---|---:|
| `HalconCpp (C++)` | 696 |
| `HCen* (C 接口)` | 104 |
| `HDevEngineCpp (C++)` | 58 |
| `HDevProcedure (C++)` | 34 |
| `HDevEngine (C++)` | 26 |
| `HDevProcedureCall (C++)` | 22 |
| `HDevProgram (C++)` | 17 |
| `HDevOperatorImpl (C++)` | 17 |
| `HDevOperatorImplCpp (C++)` | 17 |
| `VHTupleElementData (C++)` | 16 |
| `HDevProgramCall (C++)` | 14 |
| `HDevEngineException (C++)` | 10 |
| `(自由函数) (C++)` | 8 |
| `HException (C++)` | 6 |
| `HTuple (C++)` | 5 |
| `HSmartPtr (C++)` | 5 |
| `HDevParseErrors (C++)` | 4 |
| `HDevProgramGenerator (C++)` | 2 |
| `HString (C++)` | 2 |
| `HVector (C++)` | 1 |
| `HSmartPtrRef (C++)` | 1 |
| **合计** | **1065** |

