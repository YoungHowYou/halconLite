"""Generate mathematics operator hrun A/B audit programs."""
import csv
from pathlib import Path
from gen_operator_pilot import document, IMAGE

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "hdev" / "operators"

ONE_OUTPUT = {
    "hom_mat2d_determinant", "hom_mat3d_determinant", "angle_lx",
    "hom_mat3d_to_pose", "dual_quat_to_pose", "pose_to_dual_quat",
}


def main():
    with (ROOT / "build/acceptance/operators/manifest.tsv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    generated = 0
    pending = []
    for row in rows:
        if row["batch"] != "07-mathematics":
            continue
        name = row["name"]
        setup = ["hom_mat2d_identity (HomMat)", "hom_mat3d_identity (HomMat3)",
                 "create_pose (1, 2, 3, 0.1, 0.2, 0.3, 'Rp+T', 'gba', 'point', Pose)",
                 "pose_to_dual_quat (Pose, DualQuat)",
                 "cam_par_to_cam_mat ([0.016,0,0.0000074,0.0000074,320,240,640,480], CamMat, ImageWidth, ImageHeight)"]
        call = None
        if name in {"hom_mat2d_identity", "hom_mat3d_identity"}:
            call = f"{name} (Result)"
        elif name in {"hom_mat2d_translate", "hom_mat2d_translate_local"}:
            call = f"{name} (HomMat, 1, 2, Result)"
        elif name == "hom_mat2d_rotate":
            call = "hom_mat2d_rotate (HomMat, 0.2, 0, 0, Result)"
        elif name == "hom_mat2d_rotate_local":
            call = "hom_mat2d_rotate_local (HomMat, 0.2, Result)"
        elif name == "hom_mat2d_scale":
            call = "hom_mat2d_scale (HomMat, 2, 3, 0, 0, Result)"
        elif name == "hom_mat2d_scale_local":
            call = "hom_mat2d_scale_local (HomMat, 2, 3, Result)"
        elif name in {"hom_mat2d_compose", "hom_mat3d_compose", "pose_compose", "quat_compose", "dual_quat_compose"}:
            second = "DualQuat" if name == "dual_quat_compose" else ("Pose" if name == "pose_compose" else ("[1,0,0,0]" if name == "quat_compose" else ("HomMat3" if name == "hom_mat3d_compose" else "HomMat")))
            first = second
            call = f"{name} ({first}, {second}, Result)"
        elif name in {"hom_mat2d_invert", "hom_mat3d_invert", "hom_mat2d_transpose", "hom_mat3d_transpose", "pose_invert"}:
            source = "Pose" if name == "pose_invert" else ("HomMat3" if name.startswith("hom_mat3d") else "HomMat")
            call = f"{name} ({source}, Result)"
        elif name in {"hom_mat2d_determinant", "hom_mat3d_determinant", "hom_mat3d_to_pose", "dual_quat_to_pose", "pose_to_dual_quat"}:
            source = "Pose" if name == "pose_to_dual_quat" else ("DualQuat" if name == "dual_quat_to_pose" else ("HomMat3" if name.startswith("hom_mat3d") else "HomMat"))
            call = f"{name} ({source}, Value0)"
        elif name in {"hom_mat2d_to_affine_par"}:
            call = "hom_mat2d_to_affine_par (HomMat, Value0, Value1, Value2, Value3, Value4, Value5)"
        elif name in {"affine_trans_pixel", "affine_trans_point_2d", "projective_trans_pixel"}:
            call = f"{name} (HomMat, 1, 2, Value0, Value1)"
        elif name == "projective_trans_point_2d":
            call = "projective_trans_point_2d (HomMat, 1, 2, 1, Value0, Value1, Value2)"
        elif name == "affine_trans_point_3d":
            call = "affine_trans_point_3d (HomMat3, 1, 2, 3, Value0, Value1, Value2)"
        elif name == "distance_pp":
            call = "distance_pp (0, 0, 3, 4, Value0)"
        elif name == "angle_lx":
            call = "angle_lx (0, 0, 1, 1, Value0)"
        elif name == "vector_to_rigid":
            call = "vector_to_rigid ([0,1], [0,0], [1,2], [2,2], Result)"
        elif name == "vector_angle_to_rigid":
            call = "vector_angle_to_rigid (0, 0, 0, 1, 2, 0.2, Result)"
        elif name == "create_pose":
            call = "create_pose (1, 2, 3, 0.1, 0.2, 0.3, 'Rp+T', 'gba', 'point', Result)"
        elif name == "pose_to_hom_mat3d":
            call = "pose_to_hom_mat3d (Pose, Result)"
        elif name == "quat_to_hom_mat3d":
            call = "quat_to_hom_mat3d ([1,0,0,0], Result)"
        elif name == "hom_mat3d_translate":
            call = "hom_mat3d_translate (HomMat3, 1, 2, 3, Result)"
        elif name == "hom_mat3d_translate_local":
            call = "hom_mat3d_translate_local (HomMat3, 1, 2, 3, Result)"
        elif name == "hom_mat3d_rotate":
            call = "hom_mat3d_rotate (HomMat3, 0.2, 'x', 0, 0, 0, Result)"
        elif name == "hom_mat3d_rotate_local":
            call = "hom_mat3d_rotate_local (HomMat3, 0.2, 'x', Result)"
        elif name == "hom_mat3d_scale_local":
            call = "hom_mat3d_scale_local (HomMat3, 2, 3, 4, Result)"
        elif name == "project_point_hom_mat3d":
            call = "project_point_hom_mat3d (HomMat3, 1, 2, 3, Value0, Value1)"
        elif name == "project_hom_point_hom_mat3d":
            call = "project_hom_point_hom_mat3d (HomMat3, 1, 2, 3, 1, Value0, Value1, Value2)"
        elif name == "cam_par_to_cam_mat":
            call = "cam_par_to_cam_mat ([0.016,0,0.0000074,0.0000074,320,240,640,480], Value0, Value1, Value2)"
        elif name == "cam_mat_to_cam_par":
            call = "cam_mat_to_cam_par (CamMat, 0.008, 640, 480, Value0)"
        elif name == "cam_par_pose_to_hom_mat3d":
            call = "cam_par_pose_to_hom_mat3d ([0.016,0,0.0000074,0.0000074,320,240,640,480], Pose, Result)"
        elif name == "decompose3":
            setup = [f"read_image (Image, '{IMAGE}')"]
            call = "decompose3 (Image, Result0, Result1, Result2)"
        elif name in {"projective_trans_image", "projective_trans_image_size"}:
            setup = [f"read_image (FullImage, '{IMAGE}')",
                     "crop_rectangle1 (FullImage, Image, 0, 0, 15, 15)",
                     "hom_mat2d_identity (HomMat)"]
            if name == "projective_trans_image":
                call = "projective_trans_image (Image, Result, HomMat, 'bilinear', 'false', 'false')"
            else:
                call = "projective_trans_image_size (Image, Result, HomMat, 'bilinear', 16, 16, 'false')"
        if call is None:
            pending.append(name)
            continue
        (OUT / f"{name}.hdev").write_text(document(setup, call, 1000, "1 = 1"), encoding="utf-8")
        generated += 1
    print(f"RESULT: OK ({generated} mathematics fixtures, {len(pending)} pending: {','.join(pending)})")


if __name__ == "__main__":
    main()
