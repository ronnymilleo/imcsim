/**
 * @file    mna_system_storage.h
 * @brief   The private sparse storage backing an MnaSystem, shared by its real and AC solve sources.
 */

#ifndef NODALYS_MNA_SYSTEM_STORAGE_H
#define NODALYS_MNA_SYSTEM_STORAGE_H

#include "mna/mna_system.h"

#include "mna/mna_solve.h"

namespace Nodalys {

/**
 * @struct  MnaSystem::Storage
 * @brief   Private sparse matrix storage and cached symbolic/numeric LU state backing MnaSystem.
 */
struct MnaSystem::Storage {
    RealSparseCache Real;
    AcSparseCache Ac;

    /**
     * @brief   Allocates a zero-initialized square sparse matrix of dimension `size`.
     * @param[in] size  Number of rows and columns.
     */
    explicit Storage(const int size) : Real(size) {}
};

} // namespace Nodalys

#endif // NODALYS_MNA_SYSTEM_STORAGE_H
