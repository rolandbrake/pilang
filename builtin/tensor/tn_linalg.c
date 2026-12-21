#include "tn_linalg.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/pi_vm.h"
#include "tn_util.h"

static PiTensor *_tn_matrix(VM *vm, PiTensor *source)
{
    if (!source || source->ndim != 2)
        vm_error(vm, "tensor.linalg operation expects a matrix.");
    return source;
}

static double *_tn_copyMatrix(VM *vm, PiTensor *tensor)
{
    int rows = tensor->shape[0];
    int cols = tensor->shape[1];
    double *matrix = malloc(sizeof(double) * (size_t)rows * (size_t)cols);
    if (rows > 0 && cols > 0 && !matrix)
        vm_error(vm, "tensor.linalg allocation failed.");
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++)
            matrix[i * cols + j] = tensor_get(tensor, (int[]){i, j});
    return matrix;
}

static PiTensor *_tn_newMatrix(VM *vm, int rows, int cols, const double *values)
{
    int shape[2] = {rows, cols};
    PiTensor *tensor = (PiTensor *)add_obj(vm, new_tensorUninit(2, shape, TN_FLOAT64));
    for (int i = 0; i < rows * cols; i++)
        tensor_setFlat(tensor, i, values[i]);
    return tensor;
}

static Value _tn_tuple(VM *vm, int count, Value *values)
{
    List *items = list_create(sizeof(Value));
    if (!items)
        vm_error(vm, "tensor.linalg tuple allocation failed.");
    for (int i = 0; i < count; i++)
        _list_add(items, &values[i]);
    return NEW_OBJ(add_obj(vm, (Object *)new_tuple(items)));
}

static bool _tn_solveRaw(double *matrix, double *rhs, int n)
{
    for (int col = 0; col < n; col++)
    {
        int pivot = col;
        double largest = fabs(matrix[col * n + col]);
        for (int row = col + 1; row < n; row++)
        {
            double candidate = fabs(matrix[row * n + col]);
            if (candidate > largest)
            {
                largest = candidate;
                pivot = row;
            }
        }
        if (largest <= 1e-14)
            return FALSE;
        if (pivot != col)
        {
            for (int j = col; j < n; j++)
            {
                double temp = matrix[col * n + j];
                matrix[col * n + j] = matrix[pivot * n + j];
                matrix[pivot * n + j] = temp;
            }
            double temp = rhs[col];
            rhs[col] = rhs[pivot];
            rhs[pivot] = temp;
        }
        for (int row = col + 1; row < n; row++)
        {
            double factor = matrix[row * n + col] / matrix[col * n + col];
            matrix[row * n + col] = 0.0;
            for (int j = col + 1; j < n; j++)
                matrix[row * n + j] -= factor * matrix[col * n + j];
            rhs[row] -= factor * rhs[col];
        }
    }

    for (int row = n - 1; row >= 0; row--)
    {
        for (int j = row + 1; j < n; j++)
            rhs[row] -= matrix[row * n + j] * rhs[j];
        rhs[row] /= matrix[row * n + row];
    }
    return TRUE;
}

static bool _tn_eigenSymmetric(double *matrix, int n, double *values,
                               double *vectors)
{
    memset(vectors, 0, sizeof(double) * (size_t)n * (size_t)n);
    for (int i = 0; i < n; i++)
        vectors[i * n + i] = 1.0;

    int max_iterations = 50 * n * n;
    for (int iteration = 0; iteration < max_iterations; iteration++)
    {
        int p = 0, q = 0;
        double largest = 0.0;
        for (int i = 0; i < n; i++)
            for (int j = i + 1; j < n; j++)
                if (fabs(matrix[i * n + j]) > largest)
                {
                    largest = fabs(matrix[i * n + j]);
                    p = i;
                    q = j;
                }
        if (largest < 1e-13)
            break;

        double app = matrix[p * n + p];
        double aqq = matrix[q * n + q];
        double apq = matrix[p * n + q];
        double angle = 0.5 * atan2(2.0 * apq, aqq - app);
        double c = cos(angle);
        double s = sin(angle);
        for (int k = 0; k < n; k++)
        {
            if (k == p || k == q)
                continue;
            double akp = matrix[k * n + p];
            double akq = matrix[k * n + q];
            matrix[k * n + p] = matrix[p * n + k] = c * akp - s * akq;
            matrix[k * n + q] = matrix[q * n + k] = s * akp + c * akq;
        }
        matrix[p * n + p] = c * c * app - 2.0 * s * c * apq + s * s * aqq;
        matrix[q * n + q] = s * s * app + 2.0 * s * c * apq + c * c * aqq;
        matrix[p * n + q] = matrix[q * n + p] = 0.0;
        for (int k = 0; k < n; k++)
        {
            double vkp = vectors[k * n + p];
            double vkq = vectors[k * n + q];
            vectors[k * n + p] = c * vkp - s * vkq;
            vectors[k * n + q] = s * vkp + c * vkq;
        }
    }
    for (int i = 0; i < n; i++)
        values[i] = matrix[i * n + i];
    return TRUE;
}

static void _tn_sortEigen(double *values, double *vectors, int n)
{
    for (int i = 0; i < n; i++)
    {
        int best = i;
        for (int j = i + 1; j < n; j++)
            if (values[j] > values[best])
                best = j;
        if (best == i)
            continue;
        double value = values[i];
        values[i] = values[best];
        values[best] = value;
        for (int row = 0; row < n; row++)
        {
            double temp = vectors[row * n + i];
            vectors[row * n + i] = vectors[row * n + best];
            vectors[row * n + best] = temp;
        }
    }
}

typedef struct
{
    int rows;
    int cols;
    int rank;
    double *u;
    double *s;
    double *vh;
} TensorSVD;

static TensorSVD _tn_svd(VM *vm, PiTensor *source)
{
    int m = source->shape[0];
    int n = source->shape[1];
    int k = m < n ? m : n;
    double *a = _tn_copyMatrix(vm, source);
    double *ata = calloc((size_t)n * (size_t)n, sizeof(double));
    double *eigenvalues = malloc(sizeof(double) * (size_t)n);
    double *vectors = malloc(sizeof(double) * (size_t)n * (size_t)n);
    double *u = calloc((size_t)m * (size_t)k, sizeof(double));
    double *singular = malloc(sizeof(double) * (size_t)k);
    double *vh = malloc(sizeof(double) * (size_t)k * (size_t)n);
    if ((n && (!ata || !eigenvalues || !vectors)) ||
        (m && k && !u) || (k && (!singular || !vh)))
        vm_error(vm, "tensor.linalg SVD allocation failed.");

    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            for (int row = 0; row < m; row++)
                ata[i * n + j] += a[row * n + i] * a[row * n + j];
    _tn_eigenSymmetric(ata, n, eigenvalues, vectors);
    _tn_sortEigen(eigenvalues, vectors, n);

    for (int j = 0; j < k; j++)
    {
        singular[j] = sqrt(fmax(eigenvalues[j], 0.0));
        for (int col = 0; col < n; col++)
            vh[j * n + col] = vectors[col * n + j];
        if (singular[j] > 1e-14)
            for (int row = 0; row < m; row++)
                for (int col = 0; col < n; col++)
                    u[row * k + j] += a[row * n + col] * vectors[col * n + j] /
                                      singular[j];
    }

    free(a);
    free(ata);
    free(eigenvalues);
    free(vectors);
    TensorSVD result = {m, n, k, u, singular, vh};
    return result;
}

static void _tn_freeSVD(TensorSVD *svd)
{
    free(svd->u);
    free(svd->s);
    free(svd->vh);
}

Value tn_solve(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.linalg.solve expects a matrix and vector.");
    PiTensor *a = _tn_matrix(vm, AS_TENSOR(argv[0]));
    PiTensor *b = AS_TENSOR(argv[1]);
    int n = a->shape[0];
    if (a->shape[1] != n || b->ndim != 1 || b->shape[0] != n)
        vm_error(vm, "tensor.linalg.solve expects square A and matching vector b.");
    double *matrix = _tn_copyMatrix(vm, a);
    double *rhs = malloc(sizeof(double) * (size_t)n);
    if (n && !rhs)
        vm_error(vm, "tensor.linalg solve allocation failed.");
    for (int i = 0; i < n; i++)
        rhs[i] = tensor_getFlat(b, i);
    if (!_tn_solveRaw(matrix, rhs, n))
        vm_error(vm, "tensor.linalg.solve matrix is singular.");
    free(matrix);
    PiTensor *result = (PiTensor *)add_obj(vm, new_tensorUninit(1, &n, TN_FLOAT64));
    for (int i = 0; i < n; i++)
        tensor_setFlat(result, i, rhs[i]);
    free(rhs);
    return NEW_OBJ(result);
}

Value tn_inv(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.linalg.inv expects a matrix.");
    PiTensor *a = _tn_matrix(vm, AS_TENSOR(argv[0]));
    int n = a->shape[0];
    if (a->shape[1] != n)
        vm_error(vm, "tensor.linalg.inv expects a square matrix.");
    double *matrix = _tn_copyMatrix(vm, a);
    double *inverse = calloc((size_t)n * (size_t)n, sizeof(double));
    if (n && !inverse)
        vm_error(vm, "tensor.linalg inverse allocation failed.");
    for (int i = 0; i < n; i++)
        inverse[i * n + i] = 1.0;

    for (int col = 0; col < n; col++)
    {
        int pivot = col;
        for (int row = col + 1; row < n; row++)
            if (fabs(matrix[row * n + col]) > fabs(matrix[pivot * n + col]))
                pivot = row;
        if (fabs(matrix[pivot * n + col]) <= 1e-14)
            vm_error(vm, "tensor.linalg.inv matrix is singular.");
        if (pivot != col)
            for (int j = 0; j < n; j++)
            {
                double temp = matrix[col * n + j];
                matrix[col * n + j] = matrix[pivot * n + j];
                matrix[pivot * n + j] = temp;
                temp = inverse[col * n + j];
                inverse[col * n + j] = inverse[pivot * n + j];
                inverse[pivot * n + j] = temp;
            }
        double divisor = matrix[col * n + col];
        for (int j = 0; j < n; j++)
        {
            matrix[col * n + j] /= divisor;
            inverse[col * n + j] /= divisor;
        }
        for (int row = 0; row < n; row++)
        {
            if (row == col)
                continue;
            double factor = matrix[row * n + col];
            for (int j = 0; j < n; j++)
            {
                matrix[row * n + j] -= factor * matrix[col * n + j];
                inverse[row * n + j] -= factor * inverse[col * n + j];
            }
        }
    }
    PiTensor *result = _tn_newMatrix(vm, n, n, inverse);
    free(matrix);
    free(inverse);
    return NEW_OBJ(result);
}

Value tn_det(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.linalg.det expects a matrix.");
    PiTensor *a = _tn_matrix(vm, AS_TENSOR(argv[0]));
    int n = a->shape[0];
    if (a->shape[1] != n)
        vm_error(vm, "tensor.linalg.det expects a square matrix.");
    double *matrix = _tn_copyMatrix(vm, a);
    double determinant = 1.0;
    int sign = 1;
    for (int col = 0; col < n; col++)
    {
        int pivot = col;
        for (int row = col + 1; row < n; row++)
            if (fabs(matrix[row * n + col]) > fabs(matrix[pivot * n + col]))
                pivot = row;
        if (fabs(matrix[pivot * n + col]) <= 1e-14)
        {
            free(matrix);
            return _tnu_scalar(vm, TN_FLOAT64, 0.0);
        }
        if (pivot != col)
        {
            for (int j = col; j < n; j++)
            {
                double temp = matrix[col * n + j];
                matrix[col * n + j] = matrix[pivot * n + j];
                matrix[pivot * n + j] = temp;
            }
            sign = -sign;
        }
        double diagonal = matrix[col * n + col];
        determinant *= diagonal;
        for (int row = col + 1; row < n; row++)
        {
            double factor = matrix[row * n + col] / diagonal;
            for (int j = col + 1; j < n; j++)
                matrix[row * n + j] -= factor * matrix[col * n + j];
        }
    }
    free(matrix);
    return _tnu_scalar(vm, TN_FLOAT64, sign * determinant);
}

Value tn_lu(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.linalg.lu expects a matrix.");
    PiTensor *source = _tn_matrix(vm, AS_TENSOR(argv[0]));
    int n = source->shape[0];
    if (source->shape[1] != n)
        vm_error(vm, "tensor.linalg.lu currently expects a square matrix.");
    double *u = _tn_copyMatrix(vm, source);
    double *l = calloc((size_t)n * (size_t)n, sizeof(double));
    double *p = calloc((size_t)n * (size_t)n, sizeof(double));
    if (n && (!l || !p))
        vm_error(vm, "tensor.linalg.lu allocation failed.");
    for (int i = 0; i < n; i++)
        l[i * n + i] = p[i * n + i] = 1.0;

    for (int col = 0; col < n; col++)
    {
        int pivot = col;
        for (int row = col + 1; row < n; row++)
            if (fabs(u[row * n + col]) > fabs(u[pivot * n + col]))
                pivot = row;
        if (pivot != col)
        {
            for (int j = 0; j < n; j++)
            {
                double temp = u[col * n + j];
                u[col * n + j] = u[pivot * n + j];
                u[pivot * n + j] = temp;
                temp = p[col * n + j];
                p[col * n + j] = p[pivot * n + j];
                p[pivot * n + j] = temp;
                if (j < col)
                {
                    temp = l[col * n + j];
                    l[col * n + j] = l[pivot * n + j];
                    l[pivot * n + j] = temp;
                }
            }
        }
        if (fabs(u[col * n + col]) <= 1e-14)
            vm_error(vm, "tensor.linalg.lu matrix is singular.");
        for (int row = col + 1; row < n; row++)
        {
            double factor = u[row * n + col] / u[col * n + col];
            l[row * n + col] = factor;
            for (int j = col; j < n; j++)
                u[row * n + j] -= factor * u[col * n + j];
        }
    }
    PiTensor *pt = _tn_newMatrix(vm, n, n, p);
    PiTensor *lt = _tn_newMatrix(vm, n, n, l);
    PiTensor *ut = _tn_newMatrix(vm, n, n, u);
    free(p);
    free(l);
    free(u);
    Value values[3] = {NEW_OBJ(pt), NEW_OBJ(lt), NEW_OBJ(ut)};
    return _tn_tuple(vm, 3, values);
}

Value tn_qr(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.linalg.qr expects a matrix.");
    PiTensor *source = _tn_matrix(vm, AS_TENSOR(argv[0]));
    int m = source->shape[0];
    int n = source->shape[1];
    if (m < n)
        vm_error(vm, "tensor.linalg.qr requires rows >= columns.");
    double *q = calloc((size_t)m * (size_t)n, sizeof(double));
    double *r = calloc((size_t)n * (size_t)n, sizeof(double));
    if ((m && n && !q) || (n && !r))
        vm_error(vm, "tensor.linalg.qr allocation failed.");

    for (int col = 0; col < n; col++)
    {
        for (int row = 0; row < m; row++)
            q[row * n + col] = tensor_get(source, (int[]){row, col});
        for (int prev = 0; prev < col; prev++)
        {
            double projection = 0.0;
            for (int row = 0; row < m; row++)
                projection += q[row * n + prev] * q[row * n + col];
            r[prev * n + col] = projection;
            for (int row = 0; row < m; row++)
                q[row * n + col] -= projection * q[row * n + prev];
        }
        double norm = 0.0;
        for (int row = 0; row < m; row++)
            norm += q[row * n + col] * q[row * n + col];
        norm = sqrt(norm);
        if (norm <= 1e-14)
            vm_error(vm, "tensor.linalg.qr matrix has dependent columns.");
        r[col * n + col] = norm;
        for (int row = 0; row < m; row++)
            q[row * n + col] /= norm;
    }
    PiTensor *qt = _tn_newMatrix(vm, m, n, q);
    PiTensor *rt = _tn_newMatrix(vm, n, n, r);
    free(q);
    free(r);
    Value values[2] = {NEW_OBJ(qt), NEW_OBJ(rt)};
    return _tn_tuple(vm, 2, values);
}

Value tn_svd(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.linalg.svd expects a matrix.");
    PiTensor *source = _tn_matrix(vm, AS_TENSOR(argv[0]));
    TensorSVD svd = _tn_svd(vm, source);
    PiTensor *u = _tn_newMatrix(vm, svd.rows, svd.rank, svd.u);
    PiTensor *s = (PiTensor *)add_obj(
        vm, new_tensorUninit(1, &svd.rank, TN_FLOAT64));
    for (int i = 0; i < svd.rank; i++)
        tensor_setFlat(s, i, svd.s[i]);
    PiTensor *vh = _tn_newMatrix(vm, svd.rank, svd.cols, svd.vh);
    _tn_freeSVD(&svd);
    Value values[3] = {NEW_OBJ(u), NEW_OBJ(s), NEW_OBJ(vh)};
    return _tn_tuple(vm, 3, values);
}

Value tn_eig(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.linalg.eig expects a symmetric matrix.");
    PiTensor *source = _tn_matrix(vm, AS_TENSOR(argv[0]));
    int n = source->shape[0];
    if (source->shape[1] != n)
        vm_error(vm, "tensor.linalg.eig expects a square matrix.");
    double *matrix = _tn_copyMatrix(vm, source);
    double *values = malloc(sizeof(double) * (size_t)n);
    double *vectors = malloc(sizeof(double) * (size_t)n * (size_t)n);
    if (n && (!values || !vectors))
        vm_error(vm, "tensor.linalg.eig allocation failed.");
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++)
            if (fabs(matrix[i * n + j] - matrix[j * n + i]) > 1e-10)
                vm_error(vm, "tensor.linalg.eig currently requires a symmetric matrix.");
    _tn_eigenSymmetric(matrix, n, values, vectors);
    _tn_sortEigen(values, vectors, n);
    PiTensor *eigenvalues = (PiTensor *)add_obj(
        vm, new_tensorUninit(1, &n, TN_FLOAT64));
    for (int i = 0; i < n; i++)
        tensor_setFlat(eigenvalues, i, values[i]);
    PiTensor *eigenvectors = _tn_newMatrix(vm, n, n, vectors);
    free(matrix);
    free(values);
    free(vectors);
    Value result[2] = {NEW_OBJ(eigenvalues), NEW_OBJ(eigenvectors)};
    return _tn_tuple(vm, 2, result);
}

Value tn_norm(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "norm expects a tensor");
    PiTensor *tensor = AS_TENSOR(argv[0]);
    double sum_sq = 0;
    for (int i = 0; i < tensor->size; i++)
    {
        double val = tensor_getFlat(tensor, i);
        sum_sq += val * val;
    }
    return _tnu_scalar(vm, TN_FLOAT64, sqrt(sum_sq));
}

Value tn_rank(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.rank expects a matrix");

    PiTensor *A = AS_TENSOR(argv[0]);
    if (A->ndim != 2)
        vm_error(vm, "tensor.rank requires 2D tensor");

    int m = A->shape[0], n = A->shape[1];
    // Use SVD for stable rank determination; fallback to Gaussian elimination.
    // Simplified: use row reduction
    double **mat = malloc(m * sizeof(double *));
    for (int i = 0; i < m; i++)
    {
        mat[i] = malloc(n * sizeof(double));
        for (int j = 0; j < n; j++)
            mat[i][j] = tensor_get(A, (int[]){i, j});
    }

    int rank = 0;
    int row = 0;
    for (int col = 0; col < n && row < m; col++)
    {
        // Find pivot
        int pivot = -1;
        for (int i = row; i < m; i++)
        {
            if (fabs(mat[i][col]) > 1e-12)
            {
                pivot = i;
                break;
            }
        }
        if (pivot == -1)
            continue;
        // Swap rows
        double *tmp = mat[row];
        mat[row] = mat[pivot];
        mat[pivot] = tmp;
        // Eliminate below
        for (int i = row + 1; i < m; i++)
        {
            double factor = mat[i][col] / mat[row][col];
            for (int j = col; j < n; j++)
                mat[i][j] -= factor * mat[row][j];
        }
        rank++;
        row++;
    }

    for (int i = 0; i < m; i++)
        free(mat[i]);
    free(mat);
    return _tnu_scalar(vm, TN_INT64, rank);
}


Value tn_pinv(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.linalg.pinv expects a matrix.");
    PiTensor *source = _tn_matrix(vm, AS_TENSOR(argv[0]));
    TensorSVD svd = _tn_svd(vm, source);
    int m = source->shape[0], n = source->shape[1], k = svd.rank;
    double max_singular = k ? svd.s[0] : 0.0;
    double cutoff = fmax(m, n) * max_singular * 1e-12;
    double *pinv = calloc((size_t)n * (size_t)m, sizeof(double));
    if (n && m && !pinv)
        vm_error(vm, "tensor.linalg.pinv allocation failed.");
    for (int row = 0; row < n; row++)
        for (int col = 0; col < m; col++)
            for (int j = 0; j < k; j++)
                if (svd.s[j] > cutoff)
                    pinv[row * m + col] += svd.vh[j * n + row] *
                                           svd.u[col * k + j] / svd.s[j];
    PiTensor *result = _tn_newMatrix(vm, n, m, pinv);
    free(pinv);
    _tn_freeSVD(&svd);
    return NEW_OBJ(result);
}

Value tn_cholesky(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.linalg.cholesky expects a positive-definite matrix.");
    PiTensor *source = _tn_matrix(vm, AS_TENSOR(argv[0]));
    int n = source->shape[0];
    if (source->shape[1] != n)
        vm_error(vm, "tensor.linalg.cholesky expects a square matrix.");
    double *l = calloc((size_t)n * (size_t)n, sizeof(double));
    if (n && !l)
        vm_error(vm, "tensor.linalg.cholesky allocation failed.");
    for (int i = 0; i < n; i++)
        for (int j = 0; j <= i; j++)
        {
            double sum = tensor_get(source, (int[]){i, j});
            for (int k = 0; k < j; k++)
                sum -= l[i * n + k] * l[j * n + k];
            if (i == j)
            {
                if (sum <= 0.0)
                    vm_error(vm, "tensor.linalg.cholesky matrix is not positive definite.");
                l[i * n + j] = sqrt(sum);
            }
            else
                l[i * n + j] = sum / l[j * n + j];
        }
    PiTensor *result = _tn_newMatrix(vm, n, n, l);
    free(l);
    return NEW_OBJ(result);
}

Value tn_lstsq(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.linalg.lstsq expects a matrix and vector.");
    PiTensor *a = _tn_matrix(vm, AS_TENSOR(argv[0]));
    PiTensor *b = AS_TENSOR(argv[1]);
    int m = a->shape[0], n = a->shape[1];
    if (b->ndim != 1 || b->shape[0] != m)
        vm_error(vm, "tensor.linalg.lstsq expects a matching vector.");
    TensorSVD svd = _tn_svd(vm, a);
    double max_singular = svd.rank ? svd.s[0] : 0.0;
    double cutoff = fmax(m, n) * max_singular * 1e-12;
    PiTensor *result = (PiTensor *)add_obj(vm, new_tensorUninit(1, &n, TN_FLOAT64));
    for (int col = 0; col < n; col++)
    {
        double value = 0.0;
        for (int j = 0; j < svd.rank; j++)
        {
            if (svd.s[j] <= cutoff)
                continue;
            double projection = 0.0;
            for (int row = 0; row < m; row++)
                projection += svd.u[row * svd.rank + j] * tensor_getFlat(b, row);
            value += svd.vh[j * n + col] * projection / svd.s[j];
        }
        tensor_setFlat(result, col, value);
    }
    _tn_freeSVD(&svd);
    return NEW_OBJ(result);
}
